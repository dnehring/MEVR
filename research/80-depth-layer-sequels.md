<!-- SPDX-License-Identifier: MIT -->
# 80. Per-eye depth on ME2 and ME3: one depth layer for the trilogy (implementation guide)

2026-11-21, lane DEP3. A research lane: code read, no game run, no build. Ghidra's project was locked by another session's
MCP server, so native code was read from the decompile cache (`%LOCALAPPDATA%\MEVR\ghidra\out\LE1\0x76CA70.c`,
`...\LE3\0x366280.c`) and from research/sequel-render-levers.md's tables. Everything not seen in our code or in those
decompiles is **[verify]**.

Read first: [research/78](78-depth-layer.md) (ME1's depth layer: sections 3-6 and 12 are assumed below),
[research/sequel-render-levers.md](sequel-render-levers.md) (the sequels' scene-render addresses), and
[research/trilogy-seams.md](trilogy-seams.md) (how a seam is added). Ledger row R36, trilogy plan T56.

Line numbers are as of main `c0e87427` (2026-11-21); each reference also names its function or a string to search for.

## 0. The answers in short

1. **How the sequels render their eyes.** Two full engine scene renders per Present (Halcyon's SFR: `DrawDetour` runs
   `FViewportClient::Draw` twice, the second as `t_replay`), each with its own `FSceneViewState`. No one-Draw and no D3D
   replay on either sequel (ledger R02/R03 **missing**; `render_levers::SecondEyeIsReplay()` is false there). The left eye's
   colour is a backbuffer snapshot taken in the clear hook at a later pass's depth clear; the right eye's is the backbuffer at
   Present. Both are the backbuffer's size (= the scene's size); `plugin/EyeCopy` scales them into eye images of
   `MevrSeams::EyeImageSize` (the headset's size with FSR, else the backbuffer's).
2. **Where the depth is.** Each eye render draws its world into the engine's one scene depth texture in turn, then its
   foreground pass clears it (to 1.0, forward-Z) before the foreground DPG, exactly as on ME1 (the same engine code:
   LE1 `0x76CA70` and LE3 `0x366280` have the same clear block; ME2's `0x349A20` matches LE1's at 0.950). So the world's depth
   must be copied **when each eye's foreground pass begins**, and the render's end copied in its finish. The hooks exist
   in every table already (rows "foreground pass", "scene render finish", "FSceneRenderer::Render"): **no new address**.
   What is new: those two hooks installed on the sequels without sharePass, a tap for **every** eye render (ME1 taps
   render 0 only), a guard against nested scene captures (by renderer pointer), a clear seam that names the scene depth
   texture, and a seam at Halcyon's left-eye snapshot that **latches which render the left colour came from**.
3. **The projection.** Read P[10], P[11], P[14], P[15] from each eye render's first view (`renderer +0x60` -> view
   `+0xD0`, the same offsets on all three games). Mode 2 (each eye's frustum) rewrites only P[0], P[5], P[8], P[9] of the
   GPU matrix at `+0x1D0` (`MevrMetricView.h` `WriteEyeFrustum`), so `+0xD0` keeps the depth terms. ME2 and ME3 are
   forward-Z by Halcyon's own note (`g_depthWarpFlip`, le2 calcview_hook.cpp:165, le3 :189), their exact terms and near plane
   **[verify]** (`FromProjection` handles every form). Units per metre: `metric_stereo::RenderScale` (already in both hosts;
   `50 x HeadPosScale`, 100 at life size).
4. **Which frames.** The same gate (`core::Decide`) fed from each sequel's SFR branch: the world projection layer (not the
   3D cinema screen, a flat panel, mono or DIBR), a fresh pair (`stereoSource`, the pose tag not held, `CurrentPair`),
   life-size (`mevrLife`), on foot (`GameMode(m) == Mode::OnFoot`), no menu, no held view, no dip, no jump.
5. **Submission.** One common seam pair moved from LE1's `mevr_bridge.h` to `MevrSeams.h` (`DepthLayerWanted`,
   `DepthLayerInstance`, `DepthLayerActive`, `DepthLayerFrame`, `DepthLayerSubmit`), called right before each sequel's
   `g_fn.endFrame` (le2 me2_xr.cpp:3119, le3 :2879) and in their instance creation (le2 :444-452, le3 :479-486); the
   swapchain through `plugin/Swapchains` as on ME1.
6. **The split.** `plugin/DepthLayer.cpp` becomes the shared host module (settings, gate, swapchain, resample, logs,
   snapshots: 90% of today's file); the taps move to `plugin/DepthCaptureLe1.cpp` (DrawReplay/RenderLevers, LE1 unchanged)
   and a new `plugin/DepthCaptureSequel.cpp` (one file for ME2 and ME3); two new core rules (the pair latch, the source
   rect) with unit tests.
7. **Risks**, ranked in section 9; **work**: LE1 refactor 2-3 h with a same-pose check, ME2 one lane (6-10 h, three runs),
   ME3 half a lane after ME2 (3-5 h, two runs).

## 1. How each sequel renders its eyes

### 1.1 Two engine renders a Present (both sequels)

- `src/halcyon/le2/calcview_hook.cpp` `DrawDetour` (search `t_replay = true;`): the game's `FViewportClient::Draw` (pass 0),
  then `SfrReplayDrawSEH` (pass 1). `CalcViewDetour`'s SFR branch gives each pass its own view state (`g_eyeStateLeft`,
  `g_eyeState`), then the eye offset, head look, FOV fill and our `MevrMetricView::ApplyEyeOffset`/`ApplyEyeFrustum`.
  research/sequel-render-levers.md "Per lever" (its line 141 onwards) describes it; ME3's tree is the same code renamed
  (`src/halcyon/le3/calcview_hook.cpp`).
- So on the render thread a gameplay frame is two calls of `FSceneRenderer::Render` (ME2 `0x34BF70`, ME3 `0x368850`),
  measured by the accounting on both (ledger R07/R08: "scene renders per frame" 2). `plugin/RenderLevers` `SceneRenderHook`
  (RenderLevers.cpp:1519) already counts them (`t_renderIndex` 0, 1; a render into another target than the eyes' is a
  capture, index -1).
- **No one-Draw and no replay.** `RenderLevers::Install` (RenderLevers.cpp:2303) stands sharePass down on the sequels
  (`!Verified(kOneDrawSeams)`, :2333-2337), so the pass hooks, including the foreground and finish hooks, **are not
  installed there today** (:2410-2432 run only `if (gSharePassReady)`). `render_levers::SecondEyeIsReplay()` is false
  (HostServices v43; ledger R11).
- Exceptions to "two renders": ME2's `[NOOPRETRY]` third render (off by default since 2026-11-17, `sfrReplayRetry = 0`,
  ledger R01); ME2's "party" missions with an extra scene pass between pass 0 and pass 1 (le2 d3d_capture.cpp's
  `[CLEARGROUP]` comment, :1998-2020); no-op pass 1 Draws (`[STEREODEAD] ... NO-OP`, le2 me2_xr.cpp:2517-2545, its log at :2533); ME3's scene
  captures that run the Umbra branch inside an eye render (research/sequel-render-levers.md "ME3" difference 2). **So never
  map "render index 1" to "the right eye"** (section 3.4 says what to do instead).

### 1.2 Where each eye's colour comes from

| | ME2 | ME3 |
|---|---|---|
| left (pass 0) | `SfrMaybeCapturePass0AtClear` (le2 d3d_capture.cpp:1958): the backbuffer copied into `g_sfrPass0Tex` at the **second confirmed pass opening** of the Present (a group of scene-sized clears at one backbuffer-draw count, confirmed by its second clear; capture at :2032, `g_sfrPass0Caps` +1 at :2034). Lane PL measured that clear "late in pass 1: 895 of 956 draws" (comment at :1980-1982), i.e. pass 1's foreground clear | `SfrMaybeCapturePass0AtClear` (le3 d3d_capture.cpp:2418): the backbuffer at **the first scene-sized clear after pass 0 composited** to the backbuffer (`[SFRCAP2]`, capture at :2576, `g_sfrPass0Caps` +1 at :2582, `PerfFirstEyeCaptured` at :2583) |
| right (pass 1) | the backbuffer at Present (le2 me2_xr.cpp:2369, `rightSrc = backbuffer`) | the same (le3 me2_xr.cpp:2251) |
| copied | `CopyTextureToEyeFullFrame` (le2 me2_xr.cpp:2421-2422) through `MevrSeams::CopyIntoImage` (`plugin/EyeCopy`: raw copy, or FSR when the eye image is larger) | le3 me2_xr.cpp:2325-2326 |
| eye image size | `EnsureAerSwapchains` (le2 me2_xr.cpp:1110-1119): `MevrSeams::EyeImageSize(g_bbW, g_swapH, recommended...)` | le3 me2_xr.cpp:1168 |
| a fresh pair | `stereoSource = pass0 && freshPass0 && captureInEpoch` (:2366); held tags `g_sfrSourceTag.Select(...)` (:2414) | `stereoSource = pass0 && !staleCapture && captureInEpoch` (:2249); `g_sfrSourceTag.Held()` (:2312) |
| declared pose | `g_publishedEyes.Get(eye)->tag` (the pose that rendered the pair, `[POSETAG]`), :2473 | :2363 |

Both colour sources are the **backbuffer's size**; the scene depth is expected at that size: Halcyon's own "scene-sized"
test is `depth.Width == g_sceneRenderW && Height == g_sceneRenderH`, which are the backbuffer's (le2 d3d_capture.cpp:2474,
le3 :3117). ME3 has seen a taller scene depth than the backbuffer (2048x1440 against 2048x1152, `[SCENEH]`, le3
d3d_capture.cpp:2448-2470): section 4.3.

### 1.3 The thread and the context

- Halcyon's clear and draw hooks are MinHooks on d3d11's real function bodies (le2 d3d_capture.cpp:2216-2241, le3 :2791),
  so they see every call whatever the vtable.
- ME3 measured its clears **on the immediate context** (`defer=0`, le3 d3d_capture.cpp:2569) and the Draw and the clears on
  different threads (game thread and rendering thread), as ME1.
- ME2's Halcyon comment says "ME2 records its scene rendering on a DEFERRED context" (le2 d3d_capture.cpp:1928). research/13
  found that claim unsupported for these renderers ("their hooks never saw the game create one"), and ME2's UI trace saw the
  HUD's draws on the immediate context (research/le2-renderer-integration.md "Step 4"). **[verify]**: the first clear seam
  call logs `ctx->GetType()`. Everything below assumes immediate; if ME2's scene clears arrive on a deferred context, use the
  in-stream variant of section 3.3.

## 2. Where each eye's scene depth lives and when it is valid

### 2.1 The same engine order as ME1

The foreground pass (LE1 `0x76CA70`, ME2 `0x349A20`, ME3 `0x366280`, signature `(renderer, dpg = 2, int* depthDirty,
uint* dirtyBits, flag)`) in both cached decompiles: first the foreground DPG's light targets (`FSceneRenderer::
RenderDpgLightTargets`: shadow depths), then, **only if `*depthDirty != 0`** (the world drew), a block that sets the viewport
to the view family target's size (`renderer +0x18` vtable `+0x20`/`+0x18`, max depth 1.0f), calls the RHI's clear and set
render target slots (`+0x618`, `+0x520`), and zeroes the flag; then the foreground DPG. LE1's run 4 saw that clear as a
`ClearDepthStencilView` of the scene depth to 1.0 (research/78 section 12). ME2's `[CLEARMAP]` lines show two scene-sized
clears per pass on one depth resource (`27fa0@0 27fa0@0 27fa0@76 27fa0@76* 27fa0@76`, research/le2-hdr.md section 1): the
opening and the foreground's. So on ME2 and ME3, as on ME1:

- **at the foreground pass's entry** the scene depth holds the world's depth whole (both eyes: each render is the engine's
  own, no replay);
- **at the render's end** it holds 1.0 except where the foreground DPG drew (first-person weapon meshes in the foreground
  DPG, if any: on ME1 the hands were in the world pass, research/78 run 6; on the sequels Halcyon's first person is the
  third-person body, also the world's) **[verify]**;
- the next eye render overwrites it, so each eye's depth must be copied inside its own render.

### 2.2 Format, size, MSAA

- Format: ME1's is `R24G8_TYPELESS` (44) at the render's size, single-sampled. The sequels run the same D3D11 RHI
  (research/sequel-render-levers.md: the RHI vtables match slot for slot), so 44 is expected **[verify]** (the census line
  names it; `DepthLayer.cpp` `FamilyOf` already handles 44, R32 and R32G8X24 families).
- Size: ME2 = the backbuffer (4096x2304 or the first VR start's size, 16:9). ME3: the backbuffer normally, a taller target
  seen once (`[SCENEH]`).
- MSAA: Halcyon ME3 dropped its sample-count test "so anyone playing with MSAA enabled" still captures (`[MSAAOK]`, le3
  d3d_capture.cpp:2443-2448). Whether LE3 can make a multisampled scene depth is **[verify]**; CopyResource can't take one into
  our single-sampled copy. Stand down on `SampleDesc.Count != 1` (section 4.3) unless a `Texture2DMS` path is added later.

### 2.3 Halcyon's own depth code on the sequels

Both sequel trees carry upstream's DIBR depth capture (`g_depthPublished`, `RunDepthCapturePipeline`, le2 d3d_capture.cpp:
261-307 and 1794-1922; le3 the same): a copy at a scene-sized clear with a draw-count gate, only in DIBR (VR mode 3), which
`ApplyMevrBaseline` never selects. Don't reuse it: it copies at the opening clear of the *next* pass (the previous pass's
final depth, trampled to 1.0 by the foreground clear) and picks "the richest" of two competing buffers by draw count. Its
draw counters (`DepthDrawCounter`, `g_boundDepthRes` in `OMSetRenderTargetsHook` :3562) are DIBR-gated; leave them alone.

### 2.4 The hook points (all exist)

| what | row (engine/Addresses.hpp) | LE1 | ME2 | ME3 | in our code |
|---|---|---|---|---|---|
| each eye render begins/ends | "FSceneRenderer::Render" | `0x76EE20` | `0x34BF70` (row :380) | `0x368850` (`kSceneRender` :479, row :666) | `SceneRenderHook`, installed on all three |
| the world's depth whole | "foreground pass" | `0x76CA70` | `0x349A20` (row :408) | `0x366280` (`kForeground` :500, row :689) | `ForegroundHook` (RenderLevers.cpp:1049), **installed only with sharePass** |
| the render's end | "scene render finish" | `0x76DD10` | `0x34AE50` (row :411) | `0x3675D0` (`kFinish` :501, row :692) | `FinishHook` (:1063), **installed only with sharePass** |
| the scene depth's clears | d3d11 `ClearDepthStencilView` | Halcyon LE1 `NoteClearDepthStencilView`, DrawReplay | le2 `MhClearDepthStencilView` (d3d_capture.cpp:2043) | le3 `MhClearDepthStencilView` (:2606) | a new common seam (section 5.2) |
| the left colour taken | — | (pass 0 at the replay's clear) | le2 :2032-2034 | le3 :2576-2583 | a new common seam (section 5.2) |

The function rows have byte patterns and are checked at attach by the exe gate (`core/Exe`); the dump tests
(`tests/ExeTests.cpp`) cover them. **No new RVA, no `tools/rva-patterns.py` run is needed.** Both foreground and finish
signatures were read for the sequels by lanes R2/R3 (research/sequel-render-levers.md rows "foreground pass", "scene render
finish": V on both).

## 3. The capture on the sequels, step by step (the adapter `plugin/DepthCaptureSequel.cpp`)

### 3.1 RenderLevers: a "depth taps" group independent of sharePass

In `src/plugin/RenderLevers.cpp`:

1. Add `bool gDepthTapsHooked` and, in `Install` after the sharePass block (:2433), a block that runs when
   `!gSharePassReady && haveRender && DepthTapsWanted()`:
   `LeverReady("the depth layer's taps", {{row::kForeground, kForegroundRva}, {row::kFinish, kFinishRva}},
   kLayout.sceneRendererVerified && kLayout.depthTapsVerified)`, then `hook::Install(init, "foreground pass", ...,
   &ForegroundHook, gForegroundOrig)` and `hook::Install(init, "scene render finish", ..., &FinishHook, gFinishOrig)`.
   `DepthTapsWanted()` reads `[Stereo] submitDepth` once (`vr::settings_file::Int(L"Stereo", L"submitDepth", 0,
   mevr::host::SettingsPath().c_str())`): **with depth off nothing new is hooked** (research/78 section 7's "off is
   byte-identical"). Install runs at host attach (plugin/Entry.cpp:443/462), before the XR instance exists, so it can't wait
   for `DepthLayerInstance`.
2. `RenderLeversTable.hpp`: a `bool depthTapsVerified = false;` in `Layout` (:97-180); LE1 true (its taps come through the
   sharePass hooks anyway); LE2 and LE3 set true **only after the first run** of section 8 shows the hooks firing twice a
   Present (the file's own convention, :211-215).
3. A thread-local `void* t_eyeRenderer = nullptr;` set in `SceneRenderHook` (:1536-1538, next to `t_renderIndex = index`) to
   `renderer` and restored on exit (where `t_renderIndex = outer` is restored, :1679). Captures keep it (`t_renderIndex = -1`
   path, :1531-1533: set `t_eyeRenderer = nullptr` there).
4. `ForegroundHook` (:1049): keep LE1's call (`t_renderIndex == 0 && t_captureDepth == 0` -> `TellForeground()`), and add
   for the sequels: `else if (gDepthTapsHooked && t_renderIndex >= 0 && t_captureDepth == 0 && renderer == t_eyeRenderer)
   TellForegroundOf(t_renderIndex, renderer)`. The renderer test matters on ME3: its galaxy capture runs the Umbra branch
   `0x3685C0` (foreground and finish included) inside an eye render, and on ME3 RenderLevers doesn't own the capture hooks
   (`ownsSceneCaptureHooks = false`, RenderLeversTable.hpp:246), so `t_captureDepth` stays 0 there.
5. `FinishHook` (:1063): after `gFinishOrig(...)` on the eye path (before the `recorded` block), the same condition, then
   `TellRenderEnd(t_renderIndex, renderer)`; `TellRenderEnd` reads the projection under SEH: `views = *(uint8**)(renderer +
   kRendererViews)` (0x60), `count = *(int*)(renderer + 0x68)` (>= 1), `float P[16]` from `views + 0xD0`. All three offsets
   are verified on both sequels (research/sequel-render-levers.md "Layouts": `+0x60 views, +0x68 count`, view `+0xD0`).
6. A tap type for the sequels next to `EyeRenderTap` (`render_levers::SetEyeRenderTap`, :2780): `using RenderDepthTap =
   void (*)(int phase, int renderIndex, void* renderer, float const* projection)` (phase 0 foreground began, 1 render end),
   `SetRenderDepthTap(...)`. Keep LE1's tap as it is.

### 3.2 The clear seam: naming the scene depth texture

A common seam `MevrSeams::SceneDepthClear(context, dsv, flags, depth)` (section 5.2) at the top of each sequel's
`MhClearDepthStencilView`, **before** the real clear (le2 d3d_capture.cpp:2043, before `SfrMaybeCapturePass0AtClear` or
after it, either works; le3 :2606). The host's adapter, on the rendering thread:

1. Resolves the DSV's `ID3D11Texture2D` and its desc; ignores clears whose width isn't the colour source's (the
   backbuffer's: the adapter learns it from `DepthLayerFrame::colour[1]` at the last submit) or whose format isn't a depth
   family.
2. Inside an eye render (`render_levers::CurrentEyeRender()`, a new getter of `t_renderIndex` >= 0 with `t_eyeRenderer` set;
   a clear outside one is logged in the sequence and ignored):
   - the first such clear of the render is its **opening** (`Render::opening = texture`);
   - the first after the foreground began is the **foreground's clear** (`Render::foregroundClear = texture`, its value
     kept for `core::Compose`): that texture *is* the scene depth by construction. Remember it as `gSceneDepth` (the identity
     used from the next frame on; replaced when a later foreground clears another texture, logged).
3. Records the clear sequence for the first three frames and gameplay frames as ME1 does (`depth layer: frame N depth
   clears: ...`, research/78 section 8), with `ctx->GetType()` once a session (`depth layer: the scene's clears arrive on the
   immediate|deferred context`).

### 3.3 The copies

At the foreground tap (phase 0) of an eye render, when `gMayCapture` (the last submit's `core::MayCapture`, research/78
section 6.1) and the thread follows (`gThreads.Tap`): copy `gSceneDepth` (else, the first frame, this render's opening
texture; else nothing: that eye has no world copy and `ChooseSource` says `NoWorldCopy`) into `gWorld[slot]` on the immediate
context (cached from the first clear seam call: `GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE`, else stand down with one line).

At the render-end tap (phase 1): copy the same texture into `gFinal[slot]` **only if the foreground drew after its clear**
(`render_levers` counts draws between the foreground tap and the finish: `MevrSeams::PerfDraw()` is already called in every
Mh* draw hook, le2 d3d_capture.cpp:1522/1551/1571/3251, le3 :1993/2022/2042/4573-4642; have `PerfDraw`'s host body bump a
counter while a render's foreground is open). With no foreground draw the world copy is the eye's whole depth
(`Source::WorldOnly`, logged once per change as `world (the foreground drew nothing)`); with no foreground clear at all
(`*depthDirty` was 0: nothing trampled) the final copy alone (`TooFewClears`, as ME1's front end). This halves ME1's four
copies a frame in the common case (section 9 item 4). Keep the terms (`core::TermsOf(P)`) per slot.

**In-stream variant (only if ME2's clears are deferred, section 1.3):** copy the world in the clear seam itself, on the
seam's `ctx`, right before the foreground's clear goes through (the clear is the stream point the foreground tap stands
for), and the final at the next eye render's opening clear (in-stream, before it). `[Stereo] depthWorld = clear` already
names DEP1's "copy before a clear" rule; extend it to mean this on the sequels.

### 3.4 Which render belongs to which eye: the pair latch (new core rule)

Halcyon decides which render is the left eye by when it snapshots the backbuffer, not by index (section 1.1's exceptions).
So the depth follows the colour:

- a ring of **three** slots per eye-render copy set (`world`, `final`, terms, desc, the render's sequence number);
- each eye render takes a slot that is neither the latched left nor the last completed one, at its first tap;
- `FinishHook`'s tap marks its slot **completed**;
- the new seam `MevrSeams::FirstEyeColourCaptured(context, sequence)` (section 5.2), called right after Halcyon's
  `CopyResource(g_sfrPass0Tex, bb)` with the new `g_sfrPass0Caps` value, latches **left = the last completed slot** (on ME2
  this comes during pass 1, after pass 0's finish; on ME3 at pass 1's opening; with ME2's extra party pass it comes at that
  pass's second clear, after pass 0's finish: still pass 0);
- the submit takes **right = the last completed slot**, valid only if it completed after the latch and differs from left,
  and only if the latch's sequence equals the capture sequence this frame's left colour came from
  (`GetSfrPass0CaptureSeq()`, passed in `DepthLayerFrame::captureSequence`).

Put the rule in `core/vr/DepthLayer` (`struct PairLatch { int Begin(); void Completed(int slot); void LeftTaken(uint64 seq);
struct Pair { bool valid; int left, right; } Submit(uint64 seq); }`) and test it (section 7). LE1 doesn't use it (its eyes
are pass 0 and the replay of one render).

### 3.5 What the submit reads

`depthBothEyes` = the latch's pair valid and both slots have a world or a final copy fresher than `kCaptureFreshMs`; the
range from the right slot's terms (the two slots' P[10]/P[14] must agree within 1e-6, else log `depth layer: the eyes'
depth terms differ` and use neither: `BadRange`); `SourceChoice` per slot as research/78 section 3.1.

## 4. The projection, the scale, the image

### 4.1 Terms

- Each eye render's `+0xD0` is the CPU projection Halcyon's FOV fill writes; mode 2 writes only the GPU product at
  `+0x1D0` and keeps P[10], P[14] (`MevrMetricView.h` `WriteEyeFrustum`, :375-395: `P = PM` copied, then only `P[0]`, `P[5]`,
  `P[8]`, `P[9]` replaced). So both eyes share the depth terms, as on ME1.
- The form is **[verify]**: forward-Z by Halcyon's notes (both trees clear the scene depth to 1.0 per the DIBR flip's
  comment); UE3's epsilon infinite far plane (`P[10] = 1 - e`, `P[14] = -near (1 - e)`) is expected since it is the engine's
  `FPerspectiveMatrix`; the near plane (ME1 10 units) is the game's `NearClipPlane` **[verify]**. Nothing is assumed: the 10 s
  line prints P[10] P[11] P[14] P[15] with seven decimals and the engine depths at both ends (research/78 section 12 run 2).

### 4.2 Units per metre

`metric_stereo::RenderScale` (plugin/MetricStereo.cpp:133): `plan.ipdUU / plan.ipdM`, the plan the sequels publish through
`MevrSeams::PlanStereo` from `MevrPlanStereo` (le2 me2_xr.cpp:834-883; `in.unitsPerMeter = 50 x GetHeadPosScale()`, :862;
le3 :926). It returns false outside a life-size plan, which the gate's `NotLifeSize` already covers. Both hosts compile
`plugin/MetricStereo.cpp` (CMakeLists.txt:1208, :1264).

### 4.3 The source rectangle (ME3's taller target)

The resample maps the whole destination onto `srcWidth x srcHeight` texels (`ResampleConstants`, core/vr/DepthLayer.hpp)
and `Load`s at integer texel positions from the top left. The foreground block's viewport is `(0, 0, target size)` with the
family target the backbuffer (section 2.1), so a scene depth larger than the backbuffer has the eye in its top-left
`backbuffer` rectangle **[verify]**. So on the sequels:

- `srcWidth/srcHeight` = the colour source's size (not the copy's); the copy stays the whole texture (`CopyResource`);
- a new core check `bool SourceFits(depthW, depthH, colourW, colourH, samples)`: `samples == 1 && depthW >= colourW &&
  depthH >= colourH`; else `SizeMismatch` (logged with both sizes);
- `ResampleConstants` unchanged (32 bytes): a top-left rectangle needs no offset. If a run shows otherwise (alignment off by
  a constant y), add `srcX, srcY` (the struct grows to 48 bytes; update its `static_assert` and the WARP test).

### 4.4 The destination

The depth swapchain at the **colour swapchain's** size (`g_aerSwapW x g_aerSwapH`), the colour view's own `imageRect`
(`{0, 0, g_aerSwapW, g_aerSwapH}` on both sequels, le2 :2476-2477, le3 :2364-2365): ME1's rule (research/78 section 5),
including FSR's larger eye image (nearest texel of the same whole-to-whole map). On Meta's runtime ME3 then crops each
view's rect and FOV to the runtime's frustum (`[LINKFOV]`, le3 me2_xr.cpp:2716-2742); the shared submit already copies the
colour view's final rect into the depth info (`DepthLayer.cpp:1677`), so call the seam **after** that block (right before
`g_fn.endFrame`, as section 5.3 says) and the crop carries over.

## 5. The seams

### 5.1 Moved from LE1's `mevr_bridge.h` into `src/halcyon/MevrSeams.h` (group 4, "Composition")

`DepthLayerWanted()`, `DepthLayerInstance(bool)`, `DepthLayerActive()`, `struct DepthLayerFrame`, `DepthLayerSubmit(frame,
views)` (le1 mevr_bridge.h:362-391), unchanged except:

- `DepthLayerFrame` gains `std::uint64_t captureSequence = 0;` (the sequels' pass-0 capture count; LE1 leaves 0) and
  `int presentation = 0;` is not needed (the existing flags cover it);
- `colour[2]` stays `ID3D11Texture2D*` (MevrSeams.h already declares D3D types for `HudPanelDraw`).

Per research/trilogy-seams.md "How to add a seam": move the declarations, change the host definitions' namespace
(`DepthLayer.cpp:1730`, `namespace MELEVR::MevrBridge` -> `namespace MevrSeams`), rename LE1's call sites
(le1 xr_session.cpp:373, :415, :6415-6437, `MELEVR::MevrBridge::DepthLayer*` -> `::MevrSeams::DepthLayer*`). LE1's compiled
behaviour is unchanged.

### 5.2 New common seams (render thread), declared in MevrSeams.h group 3 or 6

- `void SceneDepthClear(ID3D11DeviceContext* context, ID3D11DepthStencilView* view, unsigned flags, float depth) noexcept;`
  before the real clear in each sequel's `MhClearDepthStencilView`. Not called by LE1 (its DrawReplay and
  `NoteClearDepthStencilView` route).
- `void FirstEyeColourCaptured(ID3D11DeviceContext* context, std::uint64_t sequence) noexcept;` right after
  `g_sfrPass0Caps.fetch_add` (le2 d3d_capture.cpp:2034 with `g_sfrPass0Caps.load()`, le3 :2582). Not called by LE1. (ME2's
  `PerfFirstEyeCaptured` sits at another point, :1984, so it can't stand in.)
- Each costs one atomic load while the depth layer is off.

A capability bit `depthLayer` in `plugin/Renderer.hpp` `Caps` (:44-80): true in `RendererLe1.cpp`, and in
`RendererLe2.cpp`/`RendererLe3.cpp` once their trees call the seams; `DepthLayerWanted()` answers false where it is false.

### 5.3 The sequels' call sites (Halcyon trees, `[MEVR]`, inside `#if defined(MEVR_ASI)`)

ME2, `src/halcyon/le2/me2_xr.cpp`:
1. Instance (:426-452): in the extension loop also `strcmp(p.extensionName, "XR_KHR_composition_layer_depth") == 0` ->
   `mevrHasDepthExt = ::MevrSeams::DepthLayerWanted()`. Replace `exts[2]` and the `g_hasRefreshRateExt ? 2u : 1u` trick with
   `const char* exts[3]; uint32_t n = 0; exts[n++] = kD3D11ExtensionName; if (g_hasRefreshRateExt) exts[n++] = ...; if
   (mevrHasDepthExt) exts[n++] = "XR_KHR_composition_layer_depth";`; after a successful `xrCreateInstance`,
   `::MevrSeams::DepthLayerInstance(mevrHasDepthExt)` (LE1's order, le1 xr_session.cpp:355-415). Add the extension to the
   `xrCreateInstance` log line.
2. The SFR branch (:2340-2500): keep, per frame, `bool mevrDepthPair = stereoSource && !g_sfrSourceTag.Held() &&
   g_publishedEyes.CurrentPair() && mevrScreenLayerCount == 0;`, `int mevrDepthMode = mevrLife ? mevrPair.mode : 0;`,
   `int mevrDepthPass0Eye = mevrPair.pass0Eye;`, `ID3D11Texture2D* mevrDepthColour[2] = {leftSrc, rightSrc}` (valid while
   the branch's backbuffer reference lives: it is released at :2548, so AddRef both for the end of the frame), `uint64_t mevrDepthSeq = capSeq;`, declared before the branch so the end of the
   frame can see them (default: no pair).
3. The fade (:3101-3110): `bool mevrFading = fade != nullptr;`.
4. Right before `g_fn.endFrame(g_session, &fei)` (:3119): `if (::MevrSeams::DepthLayerActive() && rendered &&
   mevrScreenLayerCount == 0) { ::MevrSeams::DepthLayerFrame f; f.session = g_session; f.context = g_ctx; f.worldLayer =
   rendered && !flatPresentation; f.headValid = mevrFrame.headValid; f.stereo2 = ME2VR::CalcViewHook::GetVrMode() == 4 &&
   mevrDepthPair; f.metricMode = mevrDepthMode; f.pass0Eye = mevrDepthPass0Eye; f.pairFresh = mevrDepthPair; f.gameMode =
   gmRaw; f.menuOpen = ME2VR::Menu::IsOpen(); f.heldView = false; f.fading = mevrFading; f.colour[0..1] = mevrDepthColour;
   f.eyeWidth[e] = g_aerSwapW; f.eyeHeight[e] = g_aerSwapH; f.captureSequence = mevrDepthSeq; ::MevrSeams::DepthLayerSubmit(f,
   projViews); }` and always call it (also on frames without the layer) so the module ends its frame: LE1 calls it every
   Present (le1 xr_session.cpp:6413-6437). `layer.views` points at `projViews`, so the chained `next` reaches xrEndFrame.
   `mevrFrame` is in the block at :3030-3098: hoist `headValid` out of it.

ME2, `src/halcyon/le2/d3d_capture.cpp`: `::MevrSeams::SceneDepthClear(ctx, dsv, flags, depthVal);` as the first line of
`MhClearDepthStencilView` (:2045); `::MevrSeams::FirstEyeColourCaptured(ctx, g_sfrPass0Caps.load(...))` after :2034.

ME3: the same four edits in `src/halcyon/le3/me2_xr.cpp` (instance :457-486; the SFR branch :2215-2390, where the held
world-UI frame `mevrHoldWorldUi` (:2322) also makes `mevrDepthPair` false; the fade :2867-2870; before `g_fn.endFrame` :2879; game
mode `overlay.gameMode`/`ME2VR::EngineProbe::ReadGameMode()`) and `src/halcyon/le3/d3d_capture.cpp` (:2609 and after :2582).

Both trees: `git log -p -- src/halcyon` must show each edit, marked `[MEVR] research/80`.

## 6. What generalizes, and the split

### 6.1 Shared, unchanged (today's `plugin/DepthLayer.cpp`)

Settings (`LoadSettings`, :81-123: `[Stereo]` keys through `vr::settings_file`, so `[Stereo.LE2]`/`[Stereo.LE3]` override per
game and the sequel runner's `[Debug] shared = 0` file works), the extension and instance state, `ThreadFollow`, the gate
(`Submit`, :1480-1600, minus the two LE1 calls named below), the swapchain (`ChooseFormat`, `EnsureChain`, :712-797), the
resample pipeline and its timing (:819-964), the copy helpers and their GPU timing (`EnsureCopy`, `CopyInto`, `CopyTiming`,
:193-352), the snapshot images and alignment (:965-1191), the value samples, the status JSON and the 10 s line.

### 6.2 Per game

| | LE1 (`plugin/DepthCaptureLe1.cpp`, moved code) | LE2/LE3 (`plugin/DepthCaptureSequel.cpp`, new) |
|---|---|---|
| taps | `DepthClearTap`, `DepthDrawTap`, `EyeRenderTap`, census (`DepthLayer.cpp` :354-686) via `draw_replay::SetDepth*Tap`, `render_levers::SetEyeRenderTap` | the clear seam, `render_levers::SetRenderDepthTap`, `PerfDraw`'s foreground counter, the pair latch |
| context | `draw_replay::Context()` | the immediate context from the clear seam |
| the eyes | pass 0 and the replay | the latch (section 3.4) |
| held views | `MELEVR::MevrBridge::WorldUiActive()`, `GalaxyHeld(mode)` | `MevrSeams::WorldViewHeld(mode) != 0 || WorldUiOwnsGui(mode) || GalaxyOwnsPresentation(mode) || ConversationInWorld()` |
| gameplay | `gameMode == 0` | `engine::adapter::GameMode(mode) == Mode::OnFoot` (the same 0 on all three: GameAdapter.hpp:40) |

An interface between them, `plugin/DepthCapture.hpp`: `struct EyeDepth { bool world, final; Copy const* worldCopy,
*finalCopy; core::Terms terms; core::SourceChoice choice; std::uint32_t srcW, srcH; float foregroundClear; }`; `bool
TakePair(DepthLayerFrame const&, EyeDepth out[2])`; `void SetMayCapture(bool)`; `void DropCaptures()`; `bool
HeldView(int gameMode)`; `std::string CaptureStatsLine()`. `DepthLayer.cpp`'s `Submit` calls these instead of reading
`gPass`/`gFinal` directly. CMake: `DepthLayer.cpp` + `core/vr/DepthLayer.cpp` into both sequel hosts' lists (CMakeLists.txt
:1149-1215 for LE2, :1240-1290 for LE3), `DepthCaptureLe1.cpp` into `MEVR_HALCYON_HOST_SOURCES` (:799-994, where
`DepthLayer.cpp` is today, :948), `DepthCaptureSequel.cpp` into the two sequel lists. Run `python tools/parity-ledger.py
--write` after the host lists change (ctest `mevr-parity-ledger`).

### 6.3 Settings

`%LOCALAPPDATA%\MEVR\settings.ini`: `[Stereo.LE2] submitDepth = 1`, `[Stereo.LE3] submitDepth = 1` for one game; the levers as
ME1's (`depthInfiniteM`, `depthSource`, `depthWorld`). A protected sequel run reads `ASI\<GAME>MEVR.ini` alone (`[Debug]
shared = 0`, written by `prep.ps1` :176 for LE2 and :141 `Get-PreviewModConfig` for LE3's preview): add a switch
`-SubmitDepth` to `tools/le2-halcyon-run/prep.ps1` that appends `[Stereo]\r\nsubmitDepth = 1\r\n` to that file. No menu row, no
default for players (the owner decides, as on ME1).

### 6.4 Logs and snapshots

The same `depth layer:` lines in `<Win64>\Logs\LE2MEVR.log` / `LE3MEVR.log`, plus, on the sequels: `depth layer: the scene's
clears arrive on the immediate context`, `depth layer: the scene depth is <texture> WxH fmt F (learned at the foreground's
clear)`, per change `depth layer: the left eye's depth is render N's (the pair latch: ...)`, and the 10 s line's `pairs:
latched L, submitted S, no right render R, sequence mismatch M`. Snapshots: `src/plugin/TestLoop.cpp` includes
`DepthLayer.hpp` and writes `"depthLayer"` only under `MEVR_WITH_HALCYON` (:34-36, :963-964): widen both guards to the
sequel hosts. The `-depth.png` images and `snapshots\depth\<stamp>.json` alignment are game-independent (the colour source is
`DepthLayerFrame::colour[e]`).

## 7. Unit tests (`tests/DepthLayerTests.cpp`, `RunDepthLayerTests`)

1. `TestPairLatch`: (a) pass 0 completes, left taken, pass 1 completes, submit: left 0, right 1; (b) ME2's party: pass 0,
   extra pass begins, left taken during it, extra completes, pass 1 completes: left = pass 0's slot, right = pass 1's;
   (c) a no-op pass 1 (nothing completes after the latch): invalid; (d) the retry's third render: right = the retry's;
   (e) a left taken before any completion (a load's first frame): invalid; (f) the submit's sequence differs from the
   latch's: invalid; (g) three frames in a row reuse slots without handing out the latched left.
2. `TestSourceFits`: equal sizes; ME3's 2048x1440 depth with a 2048x1152 colour (fits); a narrower depth; MSAA 4 (refused).
3. The WARP resample test with `srcWidth/srcHeight` smaller than the texture (a 7x5 rectangle of a 7x8 texture into a 10x8
   slice: only the top rows read).
4. `TestRanges` with forward finite and epsilon-infinite terms at 100 units per metre (exists; add ME2's terms once a run
   prints them).
Run: `cmake --build build --config Release --target mevr-tests` then `ctest -C Release --test-dir build -R mevr-tests`, and
`build-trilogy` / `build-mono` for the hosts (CLAUDE.md "How we work").

## 8. The checks in the game (fake headset; one game run at a time)

### 8.0 ME1 first: unchanged by the refactor

Before any sequel run (the owner's rule, 2026-11-17): ME1's compiled behaviour is unchanged. `build-mono` from the branch,
`[Stereo.LE1] submitDepth = 1`, the run of research/78 section 9 (`tools/fake-headset-session.ps1 -Tag depth-refactor
-Command "tools\snapshot.ps1 -Count 3 -Interval 2 -Delay 5"`, with `tools/game-slot.ps1` / `run-lock.ps1` as that skill says):
the same `1395 of 1395 frames with depth`, both eyes `best shift (0, 0)`, values like research/78 runs 5-6.

### 8.1 ME2 (Freedom's Progress, Save 4)

```powershell
tools\le2-halcyon-run\run-lock.ps1 -Status
tools\le2-halcyon-run\prep.ps1 -Holder dep-le2 -Tag depth -BuildDir <build-trilogy>\Release -SubmitDepth
tools\le2-halcyon-run\launch.ps1 -Holder dep-le2
tools\le2-halcyon-run\load.ps1 -Holder dep-le2          # default: Freedom's Progress
tools\game-watch.ps1 -UntilWorld -TimeoutS 120
python tools\make-look-recording.py <out>.mevrrec       # a full head turn (its usage line names the options)
tools\replay.ps1 -Path <out>.mevrrec -Loop
tools\snapshot.ps1 -Count 6 -Interval 1.5 -Delay 3 -Tag depth
tools\replay.ps1 -Stop
tools\le2-halcyon-run\launch.ps1 -Holder dep-le2 -Stop
tools\le2-halcyon-run\restore.ps1 -Holder dep-le2       # once, at the end of the task
```

Read in `LE2MEVR.log` (grep `depth layer`):
1. `XR_KHR_composition_layer_depth enabled on the instance` and `render levers: ... the depth layer's taps` hooked;
2. `the scene's clears arrive on the immediate context` (else section 3.3's variant);
3. `gameplay frame 1..3 depth clears`: two scene-sized clears per eye render on one texture (opening, foreground), the
   foreground's to 1.000 (forward-Z); `the scene depth is ... 4096x2304 fmt 44` (or the first VR start's size);
4. `depth source ...` (world, or composed if the foreground drew), `the left eye's depth is render 0's`;
5. the 10 s line: `N of M frames with depth`, N near M on foot; `P[10] P[11] P[14] P[15]` (record them in this note and in
   `TestRanges`), round trip under 1% (worst at 100 m), copies 2 a frame (4 if the foreground draws), their and the pass's
   GPU ms; `pairs: ... no right render 0`;
6. the snapshots: `-left-depth.png`/`-right-depth.png` show the room, Shepard's body near, the sky black; `best shift (0, 0)`
   for both eyes, still and turning;
7. a wheel (`mode` 1, the power wheel) and a conversation (mode 5 on the 3D screen): `0 of M frames` with `not on foot` /
   `no world projection layer`, and `copies 0` there (the gate stops the copies).

Then a second run with tracked hands (`make-walk-recording.py --plan stand:900 --hands view --grip`, research/78 run 6) and,
if the party mission's extra pass is reachable by a save, a third (section 9 item 2).

### 8.2 ME3 (Save 31, the Normandy; renderer preview)

```powershell
$holder = 'dep-le3'
try {
    tools\le2-halcyon-run\prep.ps1 -Holder $holder -Game LE3 -RendererPreview -BuildDir <build-trilogy>\Release -SubmitDepth
    tools\le2-halcyon-run\launch.ps1 -Holder $holder -Game LE3 -RendererPreview
    tools\le2-halcyon-run\load.ps1 -Holder $holder -Game LE3 -RendererPreview -Save <career>\Save_0031.pcsav
    tools\game-watch.ps1 -UntilWorld -TimeoutS 120
    tools\snapshot.ps1 -Count 6 -Interval 1.5 -Delay 3 -Tag depth   # with the look replay as above
} finally {
    tools\le2-halcyon-run\launch.ps1 -Holder $holder -Game LE3 -RendererPreview -Stop
    tools\le2-halcyon-run\restore.ps1 -Holder $holder -Game LE3 -RendererPreview
}
```

The same reading as ME2, plus: the scene depth's size against the backbuffer (3072x2216 preview) and `SourceFits`;
`[SCENEH]` in `MELE3VR_Log.txt` if the target is taller (then the alignment's dy tells whether the rectangle is top-left);
the galaxy map's capture (CIC table, `mevr galaxy ...` route of research/le3-galaxy.md) causes no `depth layer` taps on the
capture's renderer (the renderer guard) and `0 of M` there (not on foot).

Write each run's numbers into a new section here ("The runs"), mark the [verify] items it answered, set
`depthTapsVerified` true for that game, and update ledger row R36 and plan T56.

## 9. Risks and open [verify] items, ranked

1. **ME2's context (high, cheap to check).** Halcyon's comment says ME2's scene is on a deferred context (section 1.3). If so,
   a copy on the immediate context at the foreground hook runs before the recorded world draws execute (flat or last
   frame's depth). The first run's context line answers it; the in-stream variant (section 3.3) is the fallback.
2. **Eye-to-render association (high).** The pair latch follows Halcyon's own snapshot, so it is right whenever the colour is;
   but ME2's party pass, no-op replays and retries were measured only through colour. The alignment `(0, 0)` on both eyes is
   the check; a right eye aligned and a left at a shift of the head's motion means the latch took the wrong render.
3. **ME3's taller scene depth and MSAA (medium).** The top-left rectangle is inferred from the foreground block's viewport
   (section 4.3), not measured; MSAA depth stands down.
4. **Copy cost at the sequels' size (medium).** ME2's 4096x2304 R24G8 is 38 MB a copy (ME1's 22 MB): four a frame would be
   150 MB, about 13.6 GB/s at 90 Hz (0.13 ms on the 4090 at ME1's size, so about 0.25 ms here [verify]); the
   foreground-drew test (section 3.3) makes it two in the usual case. A weaker GPU would pay more: the log's copy GPU ms.
5. **The projection form (medium, read every frame).** Forward-Z is Halcyon's note, not our measurement; the near plane and
   the epsilon are unread. `FromProjection` and the round trip gate cover any form; record the terms.
6. **Nested captures on ME3 (medium).** The renderer-pointer guard (section 3.1 step 4) is new: without it the galaxy
   capture's foreground would copy the capture's depth as the eye's.
7. **The foreground clear is conditional (low).** `*depthDirty == 0` (nothing drew) skips the clear; then the render's end
   is whole (`TooFewClears`): handled.
8. **Runtimes (as ME1).** SteamVR lists the extension (research/78 run 1); Meta's and VDXR's lists and formats [verify]
   (research/78 section 13 item 1). The sequels' instance asks for it only when listed.
9. **The sequels' float frame (low).** With `[Colour] hdrDisplay = 0` on an HDR display ME2 goes float and Halcyon's left-eye
   capture fails (research/le2-hdr.md): no stereo pair, so no depth; the default `-1` keeps 8 bits.
10. **The 16-swapchain limit (low).** One more swapchain (two array slices) through `plugin/Swapchains` (evictable, retried),
    as on ME1.

## 10. Work estimate

| step | game | hours | runs |
|---|---|---|---|
| seams moved to MevrSeams.h, `DepthLayer.cpp` split into shared + `DepthCaptureLe1.cpp`, capability bit, CMake, TestLoop guard | LE1 | 2-3 | 1 (section 8.0) |
| `PairLatch`, `SourceFits`, tests; RenderLevers' depth-tap group, renderer guard, `SetRenderDepthTap` | shared | 2 | — |
| `DepthCaptureSequel.cpp`; le2 tree's four edits; `prep.ps1 -SubmitDepth` | LE2 | 3-5 | 3 (section 8.1) |
| le3 tree's four edits; the rectangle and MSAA checks | LE3 | 2-3 | 2 (section 8.2) |

ME2 is one lane (6-10 h with the shared steps), ME3 half a lane after it (3-5 h). The headset judgments are ME1's
(research/78 section 10) for each game, after the fake-headset checks.

## 11. What lane DEP4 built (2026-11-21; code and offline tests, no game run)

The owner was playing ME1 in the headset, so nothing ran in a game: both trees build (`build-trilogy`, `build-mono`, /W4
/WX), `mevr-tests` passes, and the runs of section 8 are the next step (section 11.4 has their commands, updated).

### 11.1 The split (section 6), ME1 unchanged

- `src/plugin/DepthCapture.hpp` (new): what the shared module and a game's capture say to each other: `Settings`, `Copy`,
  `FamilyOf`, `CopyInto`, the shared state the taps follow (`MayCaptureNow`, `LastFrameGameplay`, `TapThread`, `NoteFault`,
  `ExpectedSize`, `SampleFrame`/`SampleLabel`: the census frames), and `capture::` (`Install`, `Take` returning a `FrameDepth`
  of two `EyeDepth`s, `HeldView`, `Gameplay`, `EndFrame`, `Drop`, `WindowText`, the log's `kPassName`). Index 0 is "the
  render pass 0's colour came from", 1 pass 1's, on every game.
- `src/plugin/DepthLayer.cpp`: the shared module (settings, gate, swapchain, resample, snapshots, value samples, status,
  the 10 s line) in the LE1 and LE2 hosts; `Submit` (:1126) reads the capture's `FrameDepth` where it read `gPass`/`gFinal`;
  the census schedule (`ScheduleSample`, :1079) is the old `ResetCapture`'s tail; the seams are `namespace MevrSeams` (the
  file's end).
- `src/plugin/DepthCaptureLe1.cpp` (new): ME1's taps moved unchanged (`DepthClearTap`, `DepthDrawTap`, `EyeRenderTap`, the
  census, `SceneSource`, `CopyWorld`), its `Take` (:409) computing `depthBothEyes`, `sizesMatch` and `ChooseSource` exactly as
  `Submit` did, `EndFrame` the old `ResetCapture`'s clear-sequence log and `EndCensus`, `Drop` the old `DropCaptures`' captures.
- The seams `DepthLayerWanted`, `DepthLayerInstance`, `DepthLayerActive`, `DepthLayerFrame` (with `captureSequence`, LE1 0) and
  `DepthLayerSubmit` moved from `src/halcyon/le1/mevr_bridge.h` into `src/halcyon/MevrSeams.h` group 4; LE1's five call sites
  in xr_session.cpp renamed to `::MevrSeams::`. Capability `renderer::Caps::depthLayer` (LE1 and LE2 true).
- **What ME1's same-behaviour run compares** (section 8.0, research/78 runs 5-6): the same lines in the same order: the
  settings line (`the world copied when the first eye's foreground pass begins (and at its draw in the replay)`), `... enabled
  on the instance; the taps are in (sharePass = 5 gives each eye its depth)`, `frame N` / `gameplay frame N depth clears: first
  eye [...] | replay [...]`, `depth targets (...)`, `depth values (...): first eye world ... | replay world ...`, `depth source
  (depthSource auto): first eye composed (...), replay composed (...)`, and the 10 s line with nothing new on ME1
  (`WindowText` is empty there): `1395 of 1395 frames with depth`, four copies a frame (22 MB each), about 0.065 ms of pass and
  0.067 ms of copies, both eyes `best shift (0, 0)` on the snapshots. Byte-identical binaries are not the check (code moved
  between files); the log is.

### 11.2 The shared core (sections 3.3, 3.4, 4.3)

`src/core/vr/DepthLayer.{hpp,cpp}`: `PairLatch` (`Begin`, `Completed`, `LeftTaken`, `Submit`; three slots; the submit clears
the latch), `SourceFits`, `TakesWorldCopyAtForeground`, `FinalCopyNeeded`, `ChooseSequelSource` (two new `SourceWhy`s:
`ForegroundDrewNothing`, `NoForegroundClear`). Tests in `tests/DepthLayerTests.cpp`: `TestPairLatch` (section 7's (a)-(g) and a
held frame), `TestSourceFits`, `TestSequelSource`, and the WARP resample run twice, the second with 7x8 source textures read
as a 7x5 rectangle (the rows below it hold a value no pixel may show).

### 11.3 ME2

- **RenderLevers' depth taps** (`src/plugin/RenderLevers.cpp`): hooked in `Install` (:2493) only where sharePass stands down,
  with `[Stereo] submitDepth = 1` read at attach and the group `depthTapsVerified` (`RenderLeversTable.hpp`: LE1 true but
  unused, LE2 true, LE3 false); the same `ForegroundHook`/`FinishHook` as LE1's, which on LE1 run exactly as before
  (`gDepthTapsHooked` false). `t_eyeRenderer` is SceneRenderHook's renderer (null inside a capture's render); phases
  `RenderPhase::Begin` (SceneRenderHook: a slot for the render), `ForegroundBegins`, `ForegroundEnds` (the pass's draws), `End`
  (after the finish; the projection from `+0x60`/`+0xD0` under SEH). A foreground or finish of another renderer is not tapped
  and is counted (`TakeDepthTapsOtherRenderer`; the 10 s line's "foreground or finish of another renderer").
- **The capture** `src/plugin/DepthCaptureSequel.cpp`: per eye render a `PairLatch` slot; the world copied at
  `ForegroundBegins` (`OnForegroundBegins`, :196) from the scene depth (learned at a foreground clear), else the render's
  opening clear's texture, else the bound depth target; the end copied at `End` (`OnEnd`, :223) only when `FinalCopyNeeded`;
  the clear seam's handler `OnClear` (:272) names the opening and the foreground's clear, drops a world copy taken from another
  texture than the one the foreground then clears (a scene depth that moved; counted), and logs the context once; `Take`
  (:363) takes the latch's pair and checks freshness, `SourceFits`, the colour sizes and the two renders' depth terms (equal
  within 1e-6, else no depth).
- **The tree** (`[MEVR] research/80`): me2_xr.cpp's instance asks for the extension only when listed and wanted (the
  `exts[3]` list, `DepthLayerInstance` after `xrCreateInstance`); the SFR branch keeps the pair's facts where its projection
  layer is made (a fresh source, not held, not head-locked cinema; the mode, `pass0Eye = swap`, the snapshot number, both colour
  sources AddRef'd until the submit); the fade sets `mevrFading`; `DepthLayerSubmit` right before `g_fn.endFrame`, after the
  runtime FOV crop. d3d_capture.cpp: `SceneDepthClear` first in `MhClearDepthStencilView`, `FirstEyeColourCaptured` after the
  left snapshot's `g_sfrPass0Caps.fetch_add`.
- **Diagnostics:** TestLoop's `"depthLayer"` block and the depth PNGs and alignment in the LE2 host too; the 10 s line's sequel
  part: `eye renders N (foreground or finish of another renderer K), pairs: latched L, submitted S, no left NL, no right render
  R, sequence mismatch M; terms differ D; world copies W, end copies E (skipped K: the foreground drew nothing; world copies
  of another texture than the foreground's clear X); clears outside an eye render C`; once: `the scene's clears arrive on the
  immediate context`, `the scene depth is <texture> WxH fmt F
  (learned at the foreground's clear)`; on change: `the left eye's depth is render N's, the right's render M's`; the first
  frames' and first gameplay frames' `depth clears: render 0 (slot S): [...] (foreground) [...] (foreground drew N) | ...`.
- **The runner:** `tools/le2-halcyon-run/prep.ps1 -SubmitDepth` (LE2 VR runs only) adds `[Stereo] submitDepth = 1` to the
  run's `ASI\LE2MEVR.ini` (`[Debug] shared = 0`).

**Deviations from the guide.** (1) `depthTapsVerified` is true on LE2 before its first run (the file's rule is "after it
ran"): the group is hooked only with the spike's `submitDepth = 1`, and without it the run of 8.1 couldn't happen. (2) A
`Begin` phase from SceneRenderHook takes the slot, because the render's opening clear comes before its foreground tap. (3)
"The foreground drew" counts the draws after the foreground's clear until the foreground pass returns, not until the finish
(whose post-process draws would always count). (4) Copies go on the device's immediate context (taken from the texture); a
deferred context's clears stand the copies down with a warning: section 3.3's in-stream variant isn't built (risk 1 stays
the first run's question). (5) The scene depth needs the colour's width exactly and at least its height (a 4096-wide shadow
depth beside a 4096-wide backbuffer can't pass for it); `SourceFits` checks the copies at the submit. (6) `prep.ps1
-SubmitDepth` refuses LE3.

### 11.4 The runs, in order (one game run at a time)

1. **ME1 unchanged** (8.0): `build-mono` from main; back up `%LOCALAPPDATA%\MEVR\settings.ini`, add `[Stereo.LE1]`
   `submitDepth = 1` (and `[Debug] requests = 1` in the deployed `ASI\LE1MEVR.ini`); `tools/fake-headset-session.ps1 -Tag
   depth-refactor -Command "tools\snapshot.ps1 -Count 3 -Interval 2 -Delay 5"`; read 11.1's list; put settings.ini back.
2. **ME2** (8.1), with `-SubmitDepth` on `prep.ps1`, the rest as written there, then 8.1's items 1-7 with the lines of 11.3:
   a `deferred context` warning means section 3.3's variant is next; `no left` or `no right render` near the frame count means
   the latch (risk 2); `foreground or finish of another renderer` near the eye renders' count means ME2's renderer pointers
   differ from the scene render's [verify].

## 12. The first runs in the game (2026-11-21, main 38dd383c, fake headset)

**ME1 unchanged by the split** (`tools/fake-headset-session.ps1 -Tag depth-refactor`, session
`%LOCALAPPDATA%\MEVR\sessions\2026-11-21_12-54-29-depth-refactor`, players' build 0.4.0+38dd383c): `1393 of 1393 frames with
depth`, four copies a frame (0.073 ms GPU), the resample pass 0.066 ms, the range as before (nearZ 0.1 m, round trip 0.99%),
no error line; both eyes `best shift (0, 0)` on all 12 snapshots, still and during the head turn. The same as runs 5-6 of
research/78.

**ME2, the first run** (`prep.ps1 -SubmitDepth`, Save 4 at Freedom's Progress, the development build from `build-trilogy`;
session `%LOCALAPPDATA%\MEVR\sessions\20261121-125740-826-LE2-depth`, restored with 0 differences). Every risk of section 9
that a run can answer came out the good way:
- `render levers: the depth layer's taps are hooked on LE2`; `XR_KHR_composition_layer_depth enabled on the instance`.
- **The immediate context** (risk 1): `the scene's clears arrive on the immediate context (the copies go on it)`. Section
  3.3's in-stream variant is not needed.
- The scene depth `4352x2448 fmt 44` (the render target, wider than the 4096x2304 eye image; the source rectangle holds),
  learned at the foreground's clear; a new texture after the load and at two later points (`it changed`), followed.
- **The pair latch** (risk 2): `the left eye's depth is render 0's, the right's render 1's (... the renderer's left-eye snapshot
  495 came after render 0 ended)`; no `another renderer`, `no left` or `no right render` counts of note.
- Source: `pass 0's render the world's (the world (the foreground drew nothing); 2 scene clears)` and the same for pass 1, so
  two copies a frame, not four.
- `890 of 890 frames with depth` on foot; off at the load, the dip and a flat panel; the range ME1's (`P[10] 0.9990000 P[14]
  -9.9899998`: the same forward epsilon form, nearZ 0.1 m at 100 units/m, round trip 0.99%).
- Values: each eye's world copy 0.694..0.999 with about 700,000 distinct values, the two eyes alike; the submitted slices
  rescaled onto 0..1.
- Cost at 4352x2448: the resample pass 0.138 ms GPU, the two copies 0.068 ms a frame (about 42 MB each).
- **Alignment: `best shift (0, 0)` in both eyes on all six snapshots** (29,500-43,800 depth edges each), still and during the
  head turn. The depth picture shows Freedom's Progress (the towers, the wires, the buildings, the barriers) and the held gun
  near and bright.

Not yet: a run with tracked hands (`make-walk-recording.py --plan stand:900 --hands view --grip`), a wheel or conversation (0
frames and 0 copies expected), ME2's party pass and retries under load (the latch), and the owner's headset. ME3 is section 8.2.

**ME2 with tracked hands** (same day, 13:04; `make-walk-recording.py --plan stand:900 --hands view --grip` replayed with
`-Inputs`; session `...-LE2-depthhands`, restored with 0 differences): Shepard's two hands and forearms and the held pistol
are in the submitted depth, nearest and brightest, their silhouettes the colour's (fingers, the gun's slide); both eyes
`best shift (0, 0)` on all four snapshots (49,700 and 51,900 depth edges). Our quads (the wrist status ring, the squad
portraits, the ammo panel, the sight ring) are separate layers and rightly not in it. The hands come in with the world copy
(the foreground drew nothing here too).

**ME2 at the Citadel** (2026-11-21 13:30; session `...-LE2-depthcitadel`, restored with 0 differences). **A busier place
without a save there:** Save 4 loaded, then `tools\console.ps1 "open BioP_CitHub"` (Zakera Ward, the security checkpoint;
the world drawn 2 s later), which opens ME2's squad selection (game mode 7): `mevr omni party` (FinalizeParty(true, 0) on
`BioSFHandler_PCPartySelection`) moves it to the Squad Weapons screen, and three `mevr omni close` (the game's own B, 5 s
apart) reach game mode 0 on foot (`mevr state` after each). During the menus every frame was `not on foot` with no depth (the
gate). On foot, with the hands replay: `769-807 of 770-807 frames with depth` per 10 s, `pairs: latched 799, submitted 799, no
left 0, no right render 0, sequence mismatch 0`; both eyes `best shift (0, 0)` on all six snapshots (hands, then a head turn;
11,000-56,000 depth edges). The depth shows the corridor, the ceiling panels, the plinth, the plants, the people standing at
the left, the robot behind the plinth, and both hands and forearms nearest. The holographic signs (translucent) are not in
it, as expected.

## 13. What lane DEP5 built for ME3 (2026-11-21; code and offline tests, no game run)

ME2's capture is ME3's: no second copy (the trilogy rule). `plugin/DepthCaptureSequel.cpp` already took what the guide lists as
ME3's differences in rules any sequel answers alike, so what is new is le3's four call sites, RenderLevers' table row for ME3, the
capability bit, the LE3 host's source list and the runner. Nothing ran in a game (the parent session ran ME2 meanwhile); section
13.4 is ME3's run.

### 13.1 le3's tree (`[MEVR] research/80`, inside `#if defined(MEVR_ASI)` where the file has the guard)

- `src/halcyon/le3/me2_xr.cpp` `BringUp`: the extension loop also finds `XR_KHR_composition_layer_depth` (:478-481, asked only
  when `MevrSeams::DepthLayerWanted()`); upstream's `exts[2]` with a count of 1 or 2 is now `exts[3]` filled from what is
  enabled (:486-490, the refresh-rate extension as before); `xrCreateInstance`'s line names the extension (:499);
  `DepthLayerInstance(mevrHasDepthExt)` after the success test (:527), before `ResolveFunctions`, LE1's and ME2's order.
- `RunFrame`: the pair's facts declared with the frame's layers (:1526-1532); in the SFR branch, where the projection layer is
  made (:2405-2419), only while the layer is active: `mevrDepthPair = stereoSource && !g_sfrSourceTag.Held() && !sfrLockedCine &&
  !mevrScreenNow && !mevrHoldWorldUi && g_publishedEyes.CurrentPair()` (the guide's gate plus ME3's two: the 3D cinema screen
  builds the world layer too but submits its own layers instead, and the held world-UI pair re-submits the last clean eyes), the
  mode (`mevrLife ? mevrPair.mode : 0`), `pass0Eye = swap`, the snapshot number `capSeq`, both colour sources AddRef'd.
- The transition fade sets `mevrFading` (:2904-2910); `DepthLayerSubmit` right before `g_fn.endFrame` (:2919-2941), after the
  `[LINKFOV]` crop (:2742-2783), so each depth info takes the colour view's cropped rect on Meta's and SteamVR's runtimes (the
  shared submit copies it). `worldLayer = rendered && mevrScreenLayerCount == 0` (the layer list's own test), `headValid` and
  `gameMode` from the frame's `overlay` (ME3's `ReadGameMode`; `engine::adapter::GameMode` maps ME3's 0 to on foot),
  `menuOpen = ME2VR::Menu::IsOpen()`; the colour references released after it. Called every Present, so the module ends its frame.
- `src/halcyon/le3/d3d_capture.cpp`: `SceneDepthClear` first in `MhClearDepthStencilView` (:2611, before Halcyon's
  `SfrMaybeCapturePass0AtClear`; the file calls `MevrSeams` unguarded, as its `PerfFirstEyeCaptured`), and
  `FirstEyeColourCaptured(ctx, g_sfrPass0Caps)` right after the left snapshot's `fetch_add` and `PerfFirstEyeCaptured` (:2584-2585).
  ME3 takes the left colour at the first scene-sized clear after pass 0 composited (`[SFRCAP2]`): pass 1's opening clear, after
  render 0's finish, so the latch's left is render 0's slot; the clear seam runs first, so that clear is already render 1's.

### 13.2 The host

- `src/plugin/RenderLeversTable.hpp` LE3 (:271-276): `depthTapsVerified = true`, set before the first run as DEP4 did for LE2
  (the group is hooked only with `submitDepth = 1`). The rows are the table's: `foreground pass` `kForeground` 0x366280 and `scene
  render finish` `kFinish` 0x3675D0 (engine/Addresses.hpp :500-501, rows :689-692, byte patterns checked at attach), the layout's
  `rendererViews` 0x60 and `viewProjectionMatrix` 0xD0 (ME3 keeps the defaults, lane R3). `plugin/Le3SceneCapture` hooks the
  capture loop, `0x365370`, `0x3685C0` and the back-buffer begin, not these two, so no double hook.
- The renderer guard (RenderLevers' `DepthTapFor`, unchanged): ME3's galaxy capture runs the Umbra branch `0x3685C0` (its
  foreground and finish included) from the capture loop at the top of an eye render, not through `0x368850`, so `t_eyeRenderer`
  stays the eye's and the capture's passes count as `foreground or finish of another renderer` (the 10 s line). Its depth clears
  come inside the eye render before the eye's foreground opens: a scene-sized one can only be the render's opening (the same
  scene depth texture) or a plain `scene` clear in the sequence; never the foreground's.
- `src/plugin/RendererLe3.cpp`: `c.depthLayer = true`; `CMakeLists.txt`: `DepthLayer.cpp`, `DepthCaptureSequel.cpp` and
  `core/vr/DepthLayer.cpp` in the LE3 host's list (:1272-1276); `src/plugin/TestLoop.cpp`: the `"depthLayer"` block and its include
  under `MEVR_WITH_HALCYON_LE3` too (:34, :965).
- **ME3's taller scene depth** (risk 3): `DepthCaptureSequel`'s `SceneSized` (:105) already takes a clear of the colour's width and
  at least its height, and `Take` (:372) checks each copy with `core::SourceFits` against the colour (the backbuffer) and reads
  the colour's `srcWidth x srcHeight` from the copy's top left; a multisampled scene depth logs once and gives no depth. Both
  unit-tested by DEP4 (`TestSourceFits` has ME3's 2048x1440 against 2048x1152; the WARP resample reads a 7x5 rectangle of 7x8).
  Whether the eye is really the top-left rectangle stays [verify] (the run's alignment).
- The projection: ME3's mode 2 (`MetricEyeFrustum = 1`, the preview's default) writes only P[0], P[5], P[8], P[9] of `+0x1D0`
  (`MevrMetricView.h`, shared with ME2), so `+0xD0`'s depth terms are both eyes'; `Take` refuses a pair whose terms differ.

### 13.3 The runner

`tools/le2-halcyon-run/prep.ps1 -SubmitDepth` takes LE3 with `-RendererPreview` (still refused for a desktop dump or an LE3 run
without the preview). The preview's mod file is a protected text (`Get-PreviewModConfig`, compared byte for byte at launch), so the
switch is one of the stretch's preview options: recorded as `previewSubmitDepth` (a stretch recorded before it reads false),
`Get-PreviewModConfig $true` appends `[Stereo]` `submitDepth = 1` (read at the host's attach by the depth taps, at the instance by
the module; `[Debug] shared = 0` keeps it this file's), and `Assert-PreviewConfig`, `Confirm-PreviewInitializedConfig`,
`Get-PreviewMissingDefaultSections` and `Wait-PreviewInitializedConfig` take `-SubmitDepth` (launch.ps1 passes the stretch's); a
reopened stretch refuses a changed `-SubmitDepth`. `test-session.ps1` checks the text, the refusal of a file without it and the
option's parsing (46 offline runner tests pass).

**ME1 and ME2 unchanged:** LE1's and LE2's code paths compile as before (RenderLevers.cpp, DepthLayer.cpp,
DepthCaptureSequel.cpp, the le1 and le2 trees are untouched but for comments in `DepthLayer.hpp`, `DepthCapture.hpp` and
`DepthCaptureSequel.cpp`'s header); the table's LE1 and LE2 layouts are untouched; LE2's `prep.ps1` path writes the same file
(the `-SubmitDepth` test now refuses only a desktop dump and LE3 without the preview, as before for LE2).

### 13.4 The run (fake headset; one game run at a time)

John_12's `Save_0090` (the Citadel hub, `BioP_CitHub`) opens into the docking officer's conversation (`citprs_citadel_docking_v_dlg`,
on the 3D screen), which holds `load.ps1` until it times out (research/75 sections 7 and 10, research/76, research/79 6.2: every
ME3 lane since used it so); pick its position 3 and wait for the world:

```powershell
$holder = 'dep-le3'
$save = 'John_12_Vanguard_021024_46e6e39\Save_0090.pcsav'
try {
    tools\le2-halcyon-run\run-lock.ps1 -Status
    tools\le2-halcyon-run\prep.ps1 -Holder $holder -Game LE3 -RendererPreview -Tag depth -BuildDir <build-trilogy> -SubmitDepth
    tools\le2-halcyon-run\launch.ps1 -Holder $holder -Game LE3 -RendererPreview
    try { tools\le2-halcyon-run\load.ps1 -Holder $holder -Game LE3 -RendererPreview -Save $save -TimeoutSeconds 90 }
    catch { "load.ps1: $_ (the docking officer's conversation holds the load)" }
    tools\console.ps1 "mevr convo pick 3"
    tools\game-watch.ps1 -UntilWorld -TimeoutS 120
    tools\snapshot.ps1 -Count 3 -Interval 2 -Delay 3 -Tag depth-still
    tools\replay.ps1 -Path "$env:LOCALAPPDATA\MEVR\depth-hands.mevrrec" -Loop -Inputs
    tools\snapshot.ps1 -Count 6 -Interval 1.5 -Delay 3 -Tag depth-hands
    tools\replay.ps1 -Stop
} finally {
    tools\le2-halcyon-run\launch.ps1 -Holder $holder -Game LE3 -RendererPreview -Stop
    tools\le2-halcyon-run\restore.ps1 -Holder $holder -Game LE3 -RendererPreview
}
```

Read in `<Win64>\Logs\LE3MEVR.log` (grep `depth layer` and `render levers: the depth layer's taps`): section 8.1's items 1-7 with
11.3's lines, plus: the docking conversation's frames counted out (`no world projection layer` / not on foot, copies 0); `the
scene depth is ... WxH fmt F` against the 3072x2216 backbuffer (taller is expected sometimes: `[SCENEH]` in `MELE3VR_Log.txt`,
then the snapshots' alignment says whether the eye is the top-left rectangle: a constant dy is the `srcX, srcY` of section 4.3);
no `multisampled` warning; `foreground or finish of another renderer` 0 on the docks (a capture there shows as a count, never as a
tap); `the left eye's depth is render 0's, the right's render 1's`; `P[10] P[14]` (record them in `TestRanges`); both eyes `best
shift (0, 0)` on the snapshots, still and with the hands. The galaxy map's capture is on the Normandy (research/le3-galaxy.md),
out of this save's reach: a later run there checks that the guard counts it.

**Builds and tests** (lane DEP5): `build-trilogy` and `build-mono` (configured with LE2 and LE3 too) build at /W4 /WX; ctest
85 of 85 on both (`mevr-le2-control-negative` failed once at -j 4 under the build's load, then passed alone and in a -j 2 rerun);
`mevr-le3-render-levers-table-tests` checks ME3's `depthTapsVerified`, its two RVAs and the view offsets.

**ME3, the first run** (2026-11-21 13:55, main 3d841c31's development build, `prep.ps1 -Game LE3 -RendererPreview
-SubmitDepth`, John_12's Save_0090; restored with 0 differences). Save_0090 opens into the docking officer's call, which holds
`load.ps1` to its timeout; `mevr convo pick 3` then reached game mode 0 in the Citadel hub's docking airlock (a small room).
`render levers: the depth layer's taps are hooked on LE3`; the extension enabled; `the scene's clears arrive on the immediate
context`; the scene depth `3072x2216 fmt 44`, the backbuffer's size (not taller here, no MSAA warning); `the left eye's depth
is render 0's, the right's render 1's`; on foot `869 of 869 frames with depth`, `pairs: latched 869, submitted 869, no left 0,
no right render 0, sequence mismatch 0`, `another renderer 0`; the same forward epsilon range as ME1 and ME2 (`P[10]
0.9990000 P[14] -9.9899998`, nearZ 0.1 m, round trip 0.99%); the resample pass 0.091 ms and two copies 0.050 ms a frame.
During the call (the 3D screen) 0 frames with depth. Values 0.944..0.961 (everything 1.8-2.6 m away: the airlock's walls).
Alignment `best shift (0, 0)` in both eyes on the six hands and head-turn snapshots; the three still ones faced a flat wall
(0 depth edges, alignment not measurable). The depth shows the airlock's wall, door frame, rail and floor.

**ME3, a second run for a crowd** (14:04, restored with 0 differences): `mevr instances SFXGame.SFXPawn` at Save_0090's
airlock lists only the player's three objects (the archetypes and the pawn): no other character is loaded until the airlock's
door opens and the docks stream in, so no crowd is reachable by teleport from this save. Depth again in both eyes at
`best shift (0, 0)` on all nine snapshots (hands, then a full head turn). A populated ME3 fixture needs a save past the door
(the docks, Purgatory, the Presidium) or a scripted door and walk.
