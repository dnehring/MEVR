<!-- SPDX-License-Identifier: MIT -->
# 83. AMD's temporal upscaler (FSR 2.x / FSR 3.1 "Super Resolution") in place of FSR 1, on all three games

2026-11-21, lane FSR3R. Desk research only: public web pages (GitHub repository pages and single source files read
online, AMD GPUOpen manuals, forum threads) and our own code. Nothing cloned, no SDK, patch, package or binary downloaded,
nothing built or run. Asked after native DLSS neural rendering was ruled out ([research/82](82-dlss-nr-native.md)).
Frame generation (FSR 3's other half) is out of scope: it doesn't apply to VR (research/22 "Upscaling").

Read first: [research/22](22-performance-levers.md) "Upscaling: FSR 1, NIS, DLSS", [research/27](27-colour.md) section 9
(the one eye-image pipeline), [research/78](78-depth-layer.md) and [research/80](80-depth-layer-sequels.md) (per-eye
depth), [research/82](82-dlss-nr-native.md) section 7 (motion vectors, history, the D3D12 bridge),
[research/37](37-single-pass-stereo.md) (ME1's one-Draw replay), [research/30](30-metric-stereo.md) (each eye's frustum).

## 0. Verdict: go later

**Recommendation: go later, not now.** On the owner's RTX 4090 all three games are render-thread-bound, so a temporal
upscaler buys almost no frames there (section 4). Its one real gain is temporal anti-aliasing of a game that has none in
VR. That gain is undercut by ghosting on the hands, the gun and every character until we have object motion vectors
(section 2.3). So:

1. Build the groundwork it shares with research/82 first: the jitter seam, camera motion vectors and history epochs
   (sections 5.2-5.4, about 3 lane-days).
2. Then prototype on ME1, off by default, with AMD's own FSR 2.2.1 D3D11 backend (MIT; section 1.3, option A).
3. Decide on the trilogy rollout from same-pose measurements of ghosting and binocular agreement (section 5.8), and the
   owner's eye.

The answers in short:

| Question | Answer |
|---|---|
| SDK and licence | AMD FSR SDK 2.4.0 "Redstone" (FidelityFX SDK successor): Super Resolution upscaler 3.1.6, temporal FSR 2 2.3.4, MIT samples. Standalone FSR 2.2.1 repo: MIT. |
| D3D11 backend from AMD's own SDK? | **None.** SDK 1.1 and later: "Only the native DirectX 12 and Vulkan backends"; custom backends are no longer supported through its API. FSR 2.2.1 ships DX12 and Vulkan backends. FSR 3.1's shaders need HLSL CS_6_2 (SM6/DXIL), which D3D11 can't run. |
| D3D11 routes that exist | (A) AMD's own DX11 backend patch for FSR 2.2.1, published in GPUOpen's Unity URP plugin repository (MIT); (B) community native-DX11 ports of FSR 3.1 (metarutaiga, MapleHinata), used by OptiScaler and Skyrim Community Shaders in VR; (C) AMD's signed D3D12 DLL behind a D3D11-to-D3D12 bridge (research/82 section 7.4); (D) our own D3D11 backend for FSR 3.1's backend interface plus SM5 shader ports. |
| Inputs | Colour: the eye's post-processed LDR picture at render size (what we have). Depth: ours, rescaled to plain forward infinite Z. Motion vectors: camera-only from depth and each eye's own previous matrix. Jitter: Halton(2,3) per frame, the same index for both eyes, added to each eye's GPU projection at its frustum write. |
| Stereo | One context per eye, each with its own history, reset together. About 0.4 GB (FSR 3.1) to 0.85 GB (FSR 2.2) of VRAM for two contexts at our sizes. |
| Cost and benefit | About 1.3 ms of GPU per frame for both eyes at 2688x2880 on a 7900 XTX-class GPU (AMD's DX12 figures; D3D11 ports slower, [verify]). It saves about 1-2 ms of scene shading on the 4090 at a 0.67 render scale: about net zero on the owner's machine, a small gain on mid-range GPUs, and nothing on the render thread. |
| Work | Groundwork about 3 lane-days. ME1 prototype about 4 lane-days and 2-3 runs. ME2 and ME3 about 1.5 lane-days each. Object motion is extra (section 5.9). |

## 1. The SDK, its licence and the D3D11 question (question 1)

### 1.1 What AMD publishes today (read 2026-11-21)

- **`GPUOpen-LibrariesAndSDKs/FidelityFX-SDK`.** The README is titled "AMD FSR SDK 2.4.0 - Redstone".
  - Its components: Super Resolution (Temporal, FSR 2) 2.3.4, Super Resolution (Upscaler, FSR 3) 3.1.6, ML Upscaling
    (FSR 4) 4.1.2, the frame generation variants and Ray Regeneration.
  - Its licence line: "AMD FSR Samples are open source, and available under the MIT license". The licence of the
    pre-built signed DLLs is **[verify]** in the package itself.
  - Its platform line: it improves "DirectX 12 or Vulkan applications".
- **FidelityFX SDK 1.1 "What's new"** (the FSR 3.1 release): "Custom backends are no longer supported. Only the native
  DirectX 12 and Vulkan backends are available through this API." The API "requires linking to a single AMD FidelityFX
  DLL, pre-built and signed by AMD".
- **The FSR 3.1 upscaler manual** (gpuopen.com, techniques/super-resolution-upscaler):
  - shader requirements HLSL CS_6_2 (CS_6_6 on 64-wide hardware);
  - "FSR requires a GPU with typed UAV load and R16G16B16A16_UNORM support";
  - quality modes NativeAA 1.0x, Quality 1.5x, Balanced 1.7x, Performance 2.0x, Ultra Performance 3.0x;
  - memory, 4K Quality: 218 MB working set, 183 MB persistent, 35 MB aliasable (RX 6700 XT, DX12);
  - it is "slightly lower" in performance than 3.0 "in exchange for higher upscaling quality".
- **`GPUOpen-Effects/FidelityFX-FSR2`.** The README is titled "FidelityFX Super Resolution 2.2 (FSR 2.2.1)". Its licence is
  the MIT text (Copyright AMD 2023). It ships backends `ffx_fsr2_dx12_x64.lib` and `ffx_fsr2_vk_x64.lib`, and says other
  backends are "available upon request".
  - **Its backend interface is API-neutral** (`src/ffx-fsr2-api/ffx_fsr2_interface.h`, read online at tag v2.2.1). `FfxFsr2Interface`
    holds twelve function pointers: `fpCreateBackendContext`, `fpGetDeviceCapabilities`, `fpDestroyBackendContext`,
    `fpCreateResource`, `fpRegisterResource`, `fpUnregisterResources`, `fpGetResourceDescription`, `fpDestroyResource`,
    `fpCreatePipeline`, `fpDestroyPipeline`, `fpScheduleGpuJob` and `fpExecuteGpuJobs`. It also has a scratch buffer the
    application allocates. Jobs are clears, copies and compute dispatches.
- **FSR 4** (ML) is DX12 and officially RDNA 3/4 only (OptiScaler's README: "officially RDNA4 and RDNA3 dGPUs only"). It is
  not a route for D3D11 or for the owner's 4090.

### 1.2 Is there a D3D11 backend? (no official one in the SDK; four routes)

| | Route | Version | Licence | Who uses it | Cost to us | Risk |
|---|---|---|---|---|---|---|
| **A** | AMD's own DX11 backend patch `0001-fsr-2.2-dx11-backend.patch`, in `GPUOpen-Effects/FidelityFX-FSR2-Unity-URP` (`src/patch/`), applied to FidelityFX-FSR2 at tag v2.2.1 (GPUOpen guide "Integrating FSR 2 into Unity URP (DX11)"). The guide: "Note that this version of the patch supports DX11 only." The plugin's own D3D11 glue (`src/fsr2_gfx_device_dx11.cpp`, read online) passes the device's **immediate context** as the FSR command list (`GetImmediateContext`, cast to `FfxCommandList`) and calls `ffxFsr2GetScratchMemorySizeDX11`, `ffxFsr2GetInterfaceDX11`, `ffxGetDeviceDX11` and `ffxGetResourceDX11` | FSR 2.2.1 | MIT ("distributed subject to the MIT license"; the patch file itself names none [verify in the file]) | GPUOpen's Unity plugin. OptiScaler's default DX11 path, "a backport from Unity renderer and has its own problems of which some were fixed by OptiScaler" (OptiScaler is GPL-3.0: its fixes can be read and copied with notice) | Smallest: a static library, our immediate context, no second device | Older quality than 3.1 (2.2's ghosting fixes, not 3.1's); the patch is over 10 MB (precompiled shader permutations, [verify]) |
| **B** | Community native-DX11 ports of FSR 3.1: `metarutaiga/FidelityFX-SDK-DX11` (66 commits; "Support for Shader Model 5.0" in its task list; wave intrinsics and 16-bit SPD still open) and `MapleHinata/FidelityFX-SDK`, branch `release-FSR3-3.1.2-DX11-Native-API`, "a modified version of" metarutaiga's | FSR 3.1.1/3.1.2 | MapleHinata's README carries AMD's MIT line. **metarutaiga's page shows no licence [verify]**: per CLAUDE.md, read for patterns, ask before copying | OptiScaler ("FSR 3.1.2 (unofficial port to native DX11)", credited to MapleHinata). Skyrim Community Shaders (GPL-3.0-or-later with exceptions), in VR: its `src/Features/Upscaling/FidelityFX.cpp` calls `ffxGetDeviceDX11_Fsr31`, `ffxGetInterfaceDX11` and `ffxFsr3ContextCreate` with `FFX_FSR3_ENABLE_UPSCALING_ONLY \| FFX_FSR3_ENABLE_AUTO_EXPOSURE` on the immediate context. PR #1514 (2025-09-23) adds the fork as `extern/FidelityFX-SDK`, and its review asks to "verify per-eye math" for a half-width motion-vector scale in VR | As A | The licence of metarutaiga's additions; community upkeep |
| **C** | AMD's signed FSR SDK DLL on a private D3D12 device on the game's adapter, the D3D11 images shared (NT handles, a fence or keyed mutex): the bridge of research/82 section 7.4 | FSR 3.1.6, and FSR 4 on RDNA 3/4 | MIT (source); the DLL's terms [verify] | OptiScaler's "w/Dx12 (via D3D11on12)" paths: "a performance penalty up to 10-ish %". Community Shaders keeps D3D12 interop for frame generation only | Bridge work shared with NR | Cross-device sync on a SINGLETHREADED D3D11 device, a second GPU queue, latency |
| **D** | Our own D3D11 backend for the FSR 3.1 backend interface (`ffx_interface.h` in the SDK's source), with the CS_6_2 shaders ported to SM5 (no wave ops, no FP16) | FSR 3.1.x | Ours (MIT) over AMD's MIT | — | The largest: what B already did | Ours to maintain |

**Choice for the prototype: A.** It is AMD-authored, MIT, on our immediate context, with no second device and no
licence question. If the measurements say temporal upscaling is worth having (section 5.8), move to B (once
metarutaiga's licence is known) or D for 3.1's quality. C follows if research/82's bridge gets built anyway.

### 1.3 What AMD's FSR 2 docs require that matters here

From the FSR 2.2.1 README (read online):

- **Inputs:**
  - colour at render size, linear only with the HDR flag;
  - depth at render size, "single float";
  - motion vectors 2x float in pixels, in the range (-width, -height)..(width, height), at render size, without jitter;
  - an optional reactive mask (R8_UNORM, 0-1, "clamp the maximum to around 0.9");
  - an optional transparency and composition mask;
  - exposure (1x1 R32_FLOAT, or auto exposure).
- **Depth flags:** `FFX_FSR2_ENABLE_DEPTH_INVERTED` and `FFX_FSR2_ENABLE_DEPTH_INFINITE`. Inverted infinite depth is
  "strongly recommend[ed]", other configurations supported.
- **Jitter:**
  - Halton(2,3) from `ffxFsr2GetJitterOffset` with `ffxFsr2GetJitterPhaseCount(renderWidth, displayWidth)`: 18, 23, 32 or 72
    phases, or `ceil(8 n^2)` for a custom ratio n;
  - in projection space `jitterX = 2 * jitterX / renderWidth`, `jitterY = -2 * jitterY / renderHeight`, a translation
    applied before the projection;
  - "Apply jitter to all rendering". A custom sequence must never give a zero vector.
- **Placement:**
  - before FSR: SSR, SSAO, denoisers, optionally exposure;
  - after FSR, at presentation size: film grain, chromatic aberration, vignette, tonemapping, bloom, depth of field,
    motion blur;
  - "for guidance purposes only".
- **Mip bias:** `log2(render / display) - 1` (Quality -1.58).
- **Reset:** `reset = true` on the first frame of a discontinuous camera change.
- **Requirements:** typed UAV loads and R16G16B16A16_UNORM.
- **Memory**, from the README's memory table (RX 6700 XT, DX12):

  | Resolution | Quality | Working set | Persistent |
  |---|---|---|---|
  | 4K | 1.5x | 448 MB | 354 MB |
  | 1440p | 1.5x | 207 MB | 164 MB |
  | 1080p | 1.5x | 115 MB | — |

- **GPU time**, from the README's performance table (DX12, without sharpening):

  | GPU | 4K Quality | 1440p Quality |
  |---|---|---|
  | RX 7900 XTX | 0.7 ms | 0.3 ms |
  | RX 6800 XT | 1.2 ms | 0.5 ms |
  | RX 5700 XT | 2.4 ms | 1.1 ms |
  | RX 590 | 5.4 ms | 2.3 ms |

- **Nothing on VR, stereo or multiple contexts.** Neither does FSR 3.1's manual, nor AMD's UE FSR 3.1.4 plugin guide,
  whose only multi-view line is "Fixed support for split-screen".

## 2. Inputs and where each comes from in our pipeline (question 2)

### 2.1 Colour: the eye's finished LDR picture (what we have, and what we lose)

- **What we have:**
  - **ME1:** the source at Halcyon's eye blit. `[MEVR] upscale` in `BlitTextureToEyeWithFill` calls
    `MevrBridge::EyeUpscale`, `src/halcyon/le1/xr_session.cpp` about line 1747. That is pass 0's backbuffer captured at
    the replay's first scene-sized clear, and pass 1's backbuffer at Present (research/78 section 3).
  - **The sequels:** the source `plugin/EyeCopy.cpp` `Copy` hands to `upscale::Copy` (research/27 section 9.2).
  - Both are 8-bit R8G8B8A8_UNORM holding sRGB-encoded values, at render size (`hdrDisplay = -1`, the default).
- **This is after the game's tonemapping, bloom and DOF** (and film grain, which `tools/vr-game-settings.ps1` turns off).
  AMD wants tonemapping, bloom and DOF after the upscaler. We can't get that: UE3's post chain is inside the scene
  render, and finding a seam between it and the scene colour, per eye, on three renderers, is research/22's "big, risky
  job". So:
  - **No HDR flag.** FSR then runs on display values. Its internal reversible tonemap and luminance heuristics see an
    already-tonemapped signal. That works (OptiScaler's many post-tonemap games, Skyrim Community Shaders' SDR path,
    `FFX_SURFACE_FORMAT_R8G8B8A8_UNORM`), but highlight and shading-change detection are weaker **[verify]** by eye.
  - **Bloom and DOF are jittered and accumulated.** Bloom is low-frequency and harmless. ME2's gameplay DOF would be
    "sharpened" by accumulation: keep `DepthOfField` off in VR gameplay (ME1 world-mode conversations already turn it
    off).
  - **An sRGB-encoded 8-bit input quantises the accumulation.** Give FSR the texture through a UNORM view (the values as
    stored), and write its output to an R16G16B16A16_UNORM (or R10G10B10A2) intermediate, never straight to 8 bits.
  - **No UI in the eye images in gameplay.** Mode 2 sends the UI to the HUD panel (`MevrHudPanelDraw`), so no UI mask is
    needed. ME3's preview has `hudPanel = false` (research/27 9.5): there the stage must stay off until its HUD panel
    is on.
- **Exposure:** an R32_FLOAT 1x1 holding 1.0, `preExposure` 1.0. Auto exposure is wrong for a tonemapped input: it would
  re-expose what the game already exposed **[verify]**.

### 2.2 Depth: ours, rescaled to plain forward infinite Z

- **What we have** (research/78 sections 3-4, research/80 section 2): per-eye copies of the engine's scene depth at render
  size. The world is copied at the foreground pass's start, the render's end in its finish, composed by `core::Compose`.
  LE1 is forward-Z with UE3's epsilon infinite plane: `d = 0.999 (1 - 10/z)` (0.999 at infinity, the sky cleared to
  1.0). ME2 and ME3 are forward-Z too (terms per frame from `FViewInfo +0xD0`, `core::FromProjection`).
- **What FSR expects:** a projection it can invert from `cameraNear`, `cameraFar` and the infinite or inverted flags (FSR
  3.1 also takes `cameraFovAngleVertical` and `viewSpaceToMetersFactor`). The epsilon form is close to but not exactly
  `1 - n/z`.
- **The input:** our own pass (5.3) writes a render-size R32_FLOAT per eye with `d' = saturate((d - rawMin) / (rawMax - rawMin))`,
  exactly the depth layer's rescale (`ResampleConstants::depthMin`/`depthScale`). That is `1 - n/z` for LE1, with the
  sky at 1.
- **The flags:** `FFX_FSR2_ENABLE_DEPTH_INFINITE`, not inverted; `cameraNear` 0.1 m, `cameraFar` +inf or 10 km (what the
  depth layer submits); `viewSpaceToMetersFactor` 0.01 at 100 units per metre.
- **The R24G8 copies can't be handed to FSR directly** (its backend makes its own SRVs; a typeless depth format needs
  R24_UNORM_X8_TYPELESS). The R32F pass sidesteps that.
- **Every frame the stage runs must carry depth:** the same gate as the depth layer (`core::Decide`, research/78 section 6).
  The stage stands down (and resets) on any frame `Decide` refuses.

### 2.3 Motion vectors: camera-only, and what that means for things that move

- **Neither game writes motion vectors in VR.** UE3's velocity pass exists only for motion blur, which the mod turns off
  (`game/SystemSettings`), and its "previous frame" in stereo was the other eye's (research/35 attempt 49).
- **Camera vectors from depth and matrices:** research/82 section 7.2's `core/vr/CameraMotion`, unchanged, in FSR's
  convention:
  - per pixel: the current clip position from the pixel centre and its depth, through `C = Inv(TVP_cur, unjittered) x
    T(pvt_prev - pvt_cur) x TVP_prev, unjittered`, the same algebra as `core/vr/ScreenMatrix` `SecondEyeCorrection`. The
    pre-view translations differ frame to frame, so the product goes in one matrix computed in double precision on the
    CPU;
  - the vector is `previous pixel - current pixel` in render pixels, y down, `motionVectorScale = (1, 1)`;
  - **both matrices unjittered** (FSR wants vectors without jitter, unless the jitter-cancellation flag is set);
  - the sky (d' = 1): the rotation-only vector, `w = 0` through the same matrix.
- **Where the matrices come from:**
  - **ME1:** the first eye's view fields captured by `RenderLevers` (`CapturedOffset(0x190)` TV, `0xD0` P, `0x1D0` TVP,
    `0x250` pvt). The second eye's are the ones `SynthesiseSecondView` writes (`plugin/RenderLevers.cpp` line 1247).
  - **ME2 and ME3:** each render's own view (the pair latch of research/80 section 3.4 says which eye).
  - Each eye's previous set is kept per eye (never the other eye's), and dropped at every history reset.
- **What camera vectors miss:** everything that moves in the world:
  - characters, skinned meshes, ragdolls, doors, vehicles, particles;
  - **the player's own hands and gun**, which move with the controllers relative to the head;
  - and the body under the view, which our body follower slides.

  FSR then fetches history from where the static world would have been. On a moving object it keeps a trail until its
  disocclusion and colour clamping reject it. This is the main risk (section 6, risk 1). The headset makes it worse: the
  gun is always in view and the eyes follow it.
- **Mitigations, in order of cost:**
  1. **A reactive mask** (0.9 where it applies) over the player's own body and gun: the first-person mesh's pixels. Of
     the ways to find them (the foreground DPG's pixels where the foreground drew, the depth closer than about 1.2 m, a
     stencil if UE3 marks it), **the depth test is the only one we have now.** Reactive means "trust this frame": those
     pixels lose temporal AA but don't ghost.
  2. **`ffxFsr2ContextGenerateReactiveMask`** (FSR's luminance heuristic from an opaque-only copy and the final colour):
     we have no opaque-only copy on ME1's replay **[verify]** on the sequels (a copy at the start of the translucency pass).
  3. **Object motion from the engine** (section 5.9): UE3's velocity pass, or the bone deltas arm IK already computes for
     the player's arms and gun.
- **The transparency and composition mask:** zero (none) to start.

### 2.4 Jitter, per eye, in each renderer

- **The sequence:** `ffxFsr2GetJitterOffset(index, phaseCount)` with `phaseCount = ffxFsr2GetJitterPhaseCount(renderW,
  eyeW)`.
  - **The phase count:** about 12 for ME1's 0.85 (2284 to 2688: ratio 1.18, `ceil(8 x 1.18^2)`) and 18 at 0.67.
  - **The index** advances once per **rendered frame that carries the stage** (not per Present: a held pair re-shown by
    Halcyon is not a new frame).
  - **The same index for both eyes** to start (`[Upscale] eyeJitter = same`; `offset` gives the right eye index + phaseCount/2
    for a later A/B on binocular shimmer).
- **Where it goes:** the GPU projection only (`TranslatedViewProjection` at `+0x1D0`, what the shaders read), never the
  CPU projection (culling, Umbra, the HUD markers) and never the FOV declared to the runtime. In UE3's row-vector
  matrices with `w = z`, NDC x is `x P[0]/z + P[8]`, so a jitter of `(jx, jy)` pixels is
  `P[8] += 2 jx / renderW` and `P[9] -= 2 jy / renderH` (times `w`, as the frustum write does), then `TVP = TV x P`.
  **[verify] the sign** with section 5.5's unit test and one snapshot: a point rendered with jitter +0.5 px x must move
  half a pixel right.
- **ME1, pass 0, and pass 1 when Halcyon's second Draw renders:** `WriteMetricFrustumRawSEH` in
  `src/halcyon/le1/render_hook.cpp` (about line 2034: `P[8] = p.p8 * w; P[9] = p.p9 * w;`). A `[MEVR]` seam adds
  `MevrBridge::EyeJitter(pass, &jx, &jy)` there.
- **ME1, sharePass 5's synthesised second eye:** `s_pass1Pending.p8/p9` (the record `RecordPass1View` hands the host,
  `render_hook.cpp` about line 2665) gets the right eye's jitter at the same seam. `SynthesiseSecondView` then builds the
  jittered GPU matrix (`P[8] = p.p8 * w`) and its inverse with no change of its own.
  - The replay's substitution keys on the first eye's uploaded bytes. Those are now the jittered pass-0 matrix, so every
    substituted draw gets the jittered pass-1 matrix.
  - The screen-space correction (`replayScreenMatrices`, `C = S2 x Inv(T x TVP2) x TVP1 x Inv(S1)`) uses the jittered
    TVPs as rendered, which is right.
  - What the replay can't substitute keeps the first eye's jitter **[verify]**: CPU-projected sprites and flares, and
    constants uploaded before the tail. That is sub-pixel, against an already wrong eye.
- **The sequels:** `MevrMetricView::WriteEyeFrustum` in `src/halcyon/MevrMetricView.h` (line 374; `P[8] = p.p8 * w`), called
  by each tree's `CalcViewDetour` through `ApplyEyeFrustum(..., t_replay, ...)` once per pass. Add the jitter for
  `pass = replay ? 1 : 0`.
- **Mode 1 frames** (the symmetric window: a narrow view, the 3D cinema screen, a VR cine) are not jittered. The stage is
  off there and resets when it comes back.
- **The frame's jitter must reach the render thread with the frame it rendered.** The game thread edits the view one
  frame before the render thread draws it.
  - **ME1:** put the index in `Pass1View` (the record is already keyed by the view's final origin), and keep a small
    ring of `(view origin, jitter index)` for pass 0 the same way.
  - **The sequels:** carry it in the pose tag `g_publishedEyes` publishes with each pass (`[POSETAG]`,
    research/sequel-eye-pose-tags.md).
  - The render thread then reads it back for the dispatch and for unjittering the matrices.
  - A frame whose jitter can't be matched gives no dispatch and a reset. Log it.
- **Mip bias** `log2(renderW / eyeW) - 1` (-1.24 at 0.85, -1.58 at 0.67) on the world's samplers only. This needs a hook
  on `ID3D11Device::CreateSamplerState`: Halcyon's capture hooks, or ours. It is optional (`[Upscale] mipBias = 1`),
  measured on its own: without it textures are blurrier than native, with it they may shimmer **[verify]**.

### 2.5 Render vs display size, sharpening, the stage's place

- **The sizes:**
  - **ME1:** render 2284x2448 to an eye of 2688x2880 on the owner's headset (Balanced's 0.85). The Quality-equivalent
    temporal scale would be 0.67 (1792x1920).
  - **ME2:** render 4352x2448 (16:9, the backbuffer) to `MevrSeams::EyeImageSize`'s image. FSR's display size is the image
    region the picture fills.
  - **ME3:** the backbuffer (3072x1728 in the preview) to its image.
  - FSR handles any ratio, NativeAA included.
- **Sharpening:** FSR's own RCAS off. Our RCAS pass (`upscale::Passes`' second draw) runs on FSR's output, with the colour
  correction and dither at its end as today (`MEVR_EYE_OUT`, `plugin/Colour`), and the same `[Upscale] sharpness`.
- **The stage replaces EASU only.** FSR writes the eye-size intermediate EASU writes today, then RCAS-with-colour draws it
  into the eye image. Everything after the upscale is unchanged on all three games.

### 2.6 History resets

research/82 section 7.3's `vr::neural::History` epochs, shared: one rule, `reset = true` on both eyes' next dispatch, on any
of these:

- a load (`render_levers::WorldDrawn` false);
- a camera cut (the depth layer's `ViewJumped`: 0.25 m or 25 degrees in a frame);
- a recentre (the floor counter);
- our dips (`TransitionFade`);
- out of gameplay and back: the cinema screen, menus, held views, `WorldUiActive`, `GalaxyHeld`;
- a mode-1 frame;
- a render or eye size change;
- ME1's one-Draw fallback toggling (`one Draw: ... Halcyon's second Draw resumes`);
- a jitter that couldn't be matched;
- a missing depth or matrix;
- the stage switching on.

Also on the engine's own camera cuts inside gameplay (a scripted camera): the view jump covers them.

## 3. Stereo (question 3)

- **One context per eye.** FSR has no multi-view; its history, locks, luminance pyramid and auto-exposure are per context.
  BeamNG does the same: its upscaling page says "Every RenderView owns its own upscaler instance and temporal history"
  and each VR eye "accumulate[s] independently".
- **Both eyes side by side in one context** is what Skyrim VR's native double-wide target forces on Community Shaders
  (their review's "half-width for x in VR"). For us it would be worse:
  - the reprojection and dilation at the seam fetch the other eye's history;
  - the luminance pyramid and the shading-change detection mix the eyes;
  - a vector that leaves one half lands in the other eye;
  - and we would have to copy both eyes into one texture first.

  Our eyes are separate textures anyway.
- **Memory, two contexts** (AMD's RX 6700 XT figures scaled by output pixels; an eye of 2688x2880 is 0.93 of 4K):

  | | Per eye | Two eyes |
  |---|---|---|
  | FSR 2.2, Quality | about 420 MB | about 0.85 GB |
  | FSR 3.1, Quality | about 205 MB | about 0.4 GB |

  At 0.85 (ratio 1.18) the render-size buffers are larger: add 10-20% **[verify]**. Our inputs add about 45 MB a frame per
  eye (render-size RG16F vectors + R32F depth).
  - The 4090's 24 GB has room (the game takes 5-8 GB).
  - On 8 GB cards it may not **[verify]**. The context's memory is logged at creation.
- **What others reported in VR:**
  - **MSFS** (forum, October 2022): FSR 2 ghosting and smearing "in the right eye only" while the left was clear,
    screenshots (left eye) clean. Later marked fixed on live.
  - **BeamNG 0.40** (forum, 2026-10-20 to 10-27): temporal upscalers in VR fixed by a community patch, then by 0.40.4. A
    Quest 3 user still saw "a faint, 2D white copy of certain assets in the right eye", and another a stutter-flicker
    "every second or two" with every AA option. XeSS and FSR 4 were judged better-looking than FSR 3.
  - **Both bugs were in one eye's path.** Our risk is the same: ME1's replayed right eye, and each eye's matrices and
    jitter bookkeeping.
- **The two eyes disagreeing:** each eye's history converges on its own, so fine detail, disocclusion decisions and the
  reactive mask can differ between the eyes, which reads as binocular shimmer. To limit it:
  - the same jitter index for both eyes;
  - identical settings;
  - resets together.

  Measure it (section 5.8): one eye reprojected onto the other by depth (`tools/stereo-check.py`, `eye-diff`), FSR against
  FSR 1.
- **UEVR, vrperfkit, OpenXR Toolkit and openvr_fsr:** no temporal upscaler of their own found. UEVR relies on the game's
  own TAA/TSR/DLSS per view; the others are spatial (FSR 1, NIS, CAS). Nothing they report applies.

## 4. Cost and benefit (question 4)

### 4.1 What it costs

- **GPU, from AMD's DX12 table scaled by output pixels** (two eyes of 2688x2880 are 1.87 x 4K), at Quality:

  | GPU | Both eyes |
  |---|---|
  | 7900 XTX class | about 1.3 ms |
  | 6800 XT class | about 2.2 ms |
  | 5700 XT class | about 4.5 ms |

  - Treating the 4090 as the 7900 XTX's class is **[verify]**.
  - The D3D11 routes (A, B, D) lack FP16 and wave intrinsics, so expect them slower: +20-50% **[verify]**, measured with
    `perf-probe`'s GPU timestamps around the dispatch.
  - FSR 1 today costs 0.14 ms per eye on the 4090 (research/32: 2118x2160 to 2824x2880), 0.28 ms a frame.
  - So the extra is about 1-1.5 ms on the owner's machine, plus the vector and depth pass (one full-screen draw per eye at
    render size, about 0.05-0.1 ms each **[verify]**).
- **Render thread:** the dispatches (FSR 2.2 issues about 10 compute jobs per context), our state save and restore around
  them, and two passes: an estimated 0.1-0.2 ms a frame **[verify]**. **A smaller render doesn't lower the render thread's
  cost**: it is draw-call and Umbra bound.
  - ME2's render work is 6-11 ms; ME3's render thread is busy 12-13 ms of a 13.8 ms frame (research/sequel-render-levers.md).
  - ME1's render thread is busy 10.6 of 11.1 ms (research/22).
- **VRAM:** section 3.

### 4.2 What it buys

- **GPU headroom from a lower render scale at about equal sharpness.** Temporal at 0.67 against FSR 1 at 0.85 shades 62%
  of the pixels.
  - ME1's GPU at Balanced is 3.2-3.7 ms median on the fake headset. Its p90 in the owner's PS VR2 sessions was 6-8 ms
    (research/60).
  - If about 70% of it scales with pixels, 0.67 saves about 1-2 ms on the 4090: **net about zero** after FSR's own cost.
  - On a GPU half as fast, both sides double (save 2-4, cost 2.6-3 ms): **a small gain at best.**
  - **Nothing on the render thread**, which is the limit on all three games on the owner's machine.
- **Anti-aliasing**, the real gain. ME LE's VR picture has no AA (research/22: "the game's AA is off" in our settings,
  **[verify]** what the games' own AA option does in Stereo 2). FSR 1 and RCAS sharpen the aliasing they are given.
  Accumulating 12-18 jittered samples per pixel would remove most edge crawl and specular shimmer on still and slowly
  turning views, which the headset shows plainly.
  - The price is ghosting on everything that moves (section 2.3). The hands and gun are always in view and always moving
    against the head.
  - So the AA gain holds only once the reactive mask (at least) covers them.
- **Against FSR 1 + 0.85:**
  - On the owner's 4090 the case is image quality only, and only if the ghosting is controlled.
  - For players on mid-range GPUs it adds a mode (Performance: temporal at 0.67 or 0.59) that FSR 1 can't make look good.
  - Which games: ME1 first (the most measurement infrastructure; the replayed right eye is the hardest case and must be
    proved anyway). ME2 next (two engine renders: the cleanest stereo case). ME3 last (a candidate renderer, its HUD
    panel off in the preview).

## 5. The design, if it goes ahead (question 5)

### 5.1 The stage and its modules (shared core, per-game adapters)

| Piece | Where | Shared? |
|---|---|---|
| Halton sequence, phase count, jitter to P[8]/P[9], unjittering, mip bias | `core/vr/TemporalUpscale` (new; game-independent, unit-tested) | All three |
| Camera motion matrix, the vector/depth shader text | `core/vr/CameraMotion` (research/82 7.2) | All three |
| History epochs | `core/vr/History` or research/82's `vr::neural::History` | All three, shared with NR |
| Host module: contexts per eye, the vector/depth pass, the dispatch with state save/restore, the reactive mask, logs, snapshot block | `plugin/TemporalUpscale.cpp/.hpp` (new), called from `plugin/Upscale.cpp` `Passes` in place of the EASU draw | All three hosts |
| The FSR library (option A: FSR 2.2.1 + AMD's DX11 patch) | `external/fsr2` (MIT, its notices kept, listed in `NOTICE.md`), built through `tools/cmake/ThirdParty.cmake`'s prebuilt cache like the other third-party libraries | — |
| Jitter seam, ME1 | `[MEVR]` in `render_hook.cpp` `WriteMetricFrustumRawSEH` and where `s_pass1Pending.p8/p9` are set; `MevrBridge::EyeJitter` in `mevr_bridge.h`, implemented in `plugin/HalcyonBridge.cpp` | LE1 adapter |
| Jitter seam, sequels | `[MEVR]` in `MevrMetricView.h` `WriteEyeFrustum` (shared header), a common seam `MevrSeams::EyeJitter(pass, &jx, &jy)` in `src/halcyon/MevrSeams.h`, defined once in `plugin/Seams.cpp` | LE2/LE3 |
| Per-eye matrices on the render thread | ME1: `RenderLevers` (captured first view, `SynthesiseSecondView`'s second); sequels: `plugin/DepthCaptureSequel.cpp`'s per-render capture plus the pair latch | Adapters |
| Depth | `plugin/DepthCapture*` copies (research/78, 80), gated by `core::Decide` | Adapters, shared gate |
| Capability | `renderer::Capabilities()` (`plugin/Renderer.hpp`): a `temporalUpscale` bit per game, never `#if MEVR_WITH_HALCYON_LEx` | — |

**The dispatch** runs on the render thread inside the Present callback, on the game's immediate context (SINGLETHREADED
device), after the eye's colour and depth exist and before RCAS-with-colour:

1. Save the compute stage's state: `CSGetShader`, `CSGetShaderResources` (all 128), `CSGetUnorderedAccessViews` (8),
   `CSGetConstantBuffers`, `CSGetSamplers`.
2. Unbind our pixel-stage SRVs of the same textures.
3. Dispatch, then put everything back.

`core/d3d11/Blit`'s pipeline-state guard is the model: extend it with a compute guard. Every call is wrapped in SEH: a
render-thread fault inside a hook hangs the game (CLAUDE.md, research/37). Any failure turns the stage off for the
session with a log line, and FSR 1 takes over.

**A held pair** (Halcyon re-showing the last pair, the depth layer's `HeldPair`) doesn't dispatch: RCAS re-draws each
eye's last FSR output. Keep the per-eye output textures. A dispatch on a re-shown frame would accumulate the same samples
twice.

### 5.2 Groundwork 1: the jitter seam (both renderers)

1. `core/vr/TemporalUpscale`:
   - `Halton(index, base)`;
   - `JitterPx(index, phaseCount)`, the same values as `ffxFsr2GetJitterOffset`; the test compares against AMD's
     formula for the first 32 indices, no zero vector;
   - `PhaseCount(renderW, displayW)`;
   - `JitteredTerms(p8, p9, w, jx, jy, renderW, renderH)`;
   - `Unjitter(P, jx, jy, renderW, renderH)`;
   - `MipBias(renderW, displayW)`.
2. The ME1 seam and the sequels' seam (5.1). Both read a per-frame `(index, jx, jy, eye)` the host publishes and log
   `temporal upscale: jitter pass N index I (jx, jy) px`.
3. The record that carries the index to the render thread (2.4), and the render thread's reader.
4. **A switch `[Upscale] jitterOnly = 1`** (file-only): jitter without the stage. The FSR 1 picture then trembles by
   sub-pixels. That is the check that the jitter reaches both eyes' pixels in the right direction: snapshot pairs at a
   paused scene, the shift measured with `tools/stereo-check.py`'s matcher.

### 5.3 Groundwork 2: camera motion vectors and the FSR depth (research/82 7.2)

1. `core/vr/CameraMotion` (shared with NR): `MotionMatrix(tvpCur, pvtCur, tvpPrev, pvtPrev)` (double precision) and the
   shader text.
   - The shader has one full-screen draw per eye at render size, with two outputs: RG16F vectors (`prev - cur` pixels,
     y down) and R32F depth rescaled as 2.2.
   - It reads the depth copy through `R24_UNORM_X8_TYPELESS`, composes world and final as `core::Compose` does, and runs
     on WARP in a ctest like `mevr-colour-shader`.
2. The unit test: a known camera move gives a known vector at chosen pixels:
   - a 1-degree yaw;
   - a 10 cm strafe at depth 2 m;
   - a 1 cm lean;
   - the sky;
   - a jittered pair unjittered.
3. The host pass in `plugin/TemporalUpscale`, fed by the adapters' matrices and depth. Snapshots `<stamp>-left-mvec.png`
   and `-right-mvec.png` (the vectors as colour, the scale in the JSON).

### 5.4 Groundwork 3: history epochs

research/82 7.3, unchanged, plus 2.6's extra reasons. Log `temporal upscale: history reset (<reason>)`, at most once a
second per reason with a count.

### 5.5 The FSR stage on ME1 (option A)

1. Vendor FSR 2.2.1 and the DX11 patch (the downloads, section 7) into `external/fsr2` with their licence files.
   - Build `ffx_fsr2_api_dx11_x64` (or the patch's name) as a static library in the third-party cache.
   - **[verify] the patch's shader permutations:** if it needs AMD's `FidelityFX_SC.exe` to compile them, that is a closed
     binary tool run at build time. Ask the owner, or compile the permutations with FXC from the Windows SDK in our build
     (`tools/cmake`).
2. `plugin/TemporalUpscale`:
   - **Create:** `ffxFsr2ContextCreate` per eye, with `maxRenderSize` = the render size, `displaySize` = the eye image's
     fill rectangle, and flags `FFX_FSR2_ENABLE_DEPTH_INFINITE` (no HDR, no inverted, no auto exposure).
   - **Dispatch:** `ffxFsr2ContextDispatch` with:
     - `color` (a UNORM SRV of the source), `depth` (our R32F), `motionVectors` (RG16F), `exposure` (1x1 1.0),
       `reactive` (5.6), `transparencyAndComposition` null, `output` (the eye-size RGBA16_UNORM intermediate, a UAV);
     - `jitterOffset` = the frame's jx, jy in pixels, its sign as AMD's sample expects **[verify]**;
     - `motionVectorScale` (1, 1); `renderSize`; `enableSharpening` false; `frameTimeDelta` in ms; `preExposure` 1;
     - `reset` from the epochs;
     - `cameraNear` 0.1 (m) or 10 (units: FSR only uses ratios **[verify]**), `cameraFar` FLT_MAX;
     - `cameraFovAngleVertical` from the eye's own vertical tangents.
   - **Check typed UAV load support for R16G16B16A16_UNORM and R11G11B10** (`D3D11_FEATURE_D3D11_OPTIONS2`
     `TypedUAVLoadAdditionalFormats`, `D3D11_FEATURE_FORMAT_SUPPORT2`). If missing: stand down, logged.
3. In `plugin/Upscale.cpp` `Passes`: when `[Upscale] method = fsr2t` (or `temporal`), the stage ran for this eye and this
   frame, and the source is the frame's fresh render, RCAS reads FSR's output instead of EASU's. Otherwise EASU, as
   today. The LE1 `EyeUpscale` seam and the sequels' `upscale::Copy` both reach `Passes`, so nothing in Halcyon's blit
   changes.
4. **Settings** in `[Upscale]` (the shared settings file, `core/vr/SettingsKeys`):

   | Key | Default | Meaning |
   |---|---|---|
   | `method` | `fsr` | `off \| fsr \| fsr2t` (`fsr2t` file-only until the headset check) |
   | `sharpness` | 0.9 | RCAS, as now |
   | `temporalScale` | 0 | 0 = the current render size; else the render scale the temporal mode wants (applies at the next launch, like the Display page's resolution) |
   | `reactive` | 1 | 5.6's mask |
   | `reactiveNearM` | 1.2 | The mask's depth limit |
   | `mipBias` | 0 | 2.4 |
   | `eyeJitter` | `same` | `same \| offset` |
   | `jitterOnly` | 0 | 5.2's check |

   Per game: `method` and `temporalScale` are performance levers, so `PerGame()` routes them (`[Upscale.LE1]`...). The
   owner's yes is needed before any default changes (memory: perf settings per game, ask before new defaults).
5. **Logs** `temporal upscale:`:
   - once at creation: the library and version, the sizes, the flags, the memory if the API reports it;
   - every 10 s: the GPU cost per eye (timestamps around the dispatch, a 4-deep ring like `upscale:`), the vector pass
     cost, frames dispatched, held, reset and why, and jitter misses.
6. **The snapshot block** `"temporalUpscale"`: method, sizes, jitter index, phase count, the last reset's reason and age,
   GPU ms. Per eye images `-fsr-in.png` (the render), `-fsr-out.png` (before RCAS), `-mvec.png` and `-reactive.png`.
7. **Offline:**
   - `mevr-upscale-preview --temporal` renders a synthetic scene (a rotating checker and thin lines at known depths,
     camera moves known) through the real `plugin/TemporalUpscale` on WARP. It writes PNGs per frame and checks that a
     still scene converges sharper than EASU and that a known camera turn leaves no trail on static edges.
   - ctest `mevr-temporal-upscale-warp`.

### 5.6 The reactive mask (first version)

- A render-size R8 per eye, written by the same vector/depth pass: 0.9 where the composed depth is nearer than
  `reactiveNearM` (the player's hands, gun and body), 0 elsewhere, a one-pixel dilation.
- On ME1 the foreground DPG's pixels (final depth not the foreground clear's value: `core::Compose`'s own test) are also
  marked, whatever their depth.
- It trades AA on the gun for no trail on the gun. The owner judges the trade in the headset.

### 5.7 The sequels

- **ME2:**
  - the matrices and depth per render from `DepthCaptureSequel`;
  - the left colour is the backbuffer snapshot at a later pass's clear (research/80 1.2), so the latch must name the
    render the left colour came from, which DEP4 already does;
  - the jitter through `WriteEyeFrustum`;
  - FSR between the source and `EyeCopy`'s image, so `EyeImageSize` must make the image larger than the picture
    (`method = fsr2t` counts as `fsr` there: `core/vr/Upscale` `EyeImageSize`);
  - DOF off in gameplay (2.1).
- **ME3:** the same, once its HUD panel is on (2.1) and its renderer accepted. Its taller scene depth (research/80 4.3): use
  the source rectangle rule.

### 5.8 The checks on the fake headset, and what only the headset judges

One game run at a time (`run-lock.ps1`), ME1 by compiled code first (CLAUDE.md), hot reload inside one launch for the A/Bs.

1. **Still:** Eden Prime's heavy cell, paused, head still.
   - Snapshots after 1 s with `fsr`, `fsr2t` at 0.85 and `fsr2t` at 0.67 against the full eye size with `off`.
   - Measured: the edge-crawl proxy (the frame-to-frame difference over 30 frames with the jitter on, along zero vectors)
     and sharpness (`tools/picture-stats.py`'s gradient).
2. **Turning head:** `make-look-recording.py`'s circle under a replay.
   - The temporal stability along our vectors (research/77 section 6.3's measure).
   - Trails on static edges: the difference from a full-size unjittered render of the same replayed pose (a second pass of
     the same recording with `method = off` at 1.0).
3. **Walking:** `make-walk-recording.py` with `-Inputs`. The same two measures.
4. **Hands:** a recording that swings the right controller with the gun drawn (`make-walk-recording.py --hands view`).
   Trail length on the gun model in snapshots, with and without the reactive mask.
5. **A cut:** a scripted camera cut, a recentre and a load. The reset log lines, and the first frame after each equal to
   the spatial picture (no history smear).
6. **Binocular agreement:** each eye reprojected onto the other by depth (`tools/stereo-check.py`, `tools/eye-diff.ps1`),
   `fsr2t` against `fsr`. A per-eye disagreement map, and its mean over the turning-head run.
7. **Cost:** `tools/perf-probe.ps1` and `perf-ab.ps1 -Key method -Values fsr,fsr2t` at the heavy cell. The GPU span, the
   render thread, frames over 11.1 ms.

**Only the headset can judge:**
- ghosting on the hands and gun in real use;
- characters walking past;
- binocular shimmer as the brain sees it;
- whether AA at 0.67 beats FSR 1 at 0.85;
- and how it combines with the runtime's reprojection (ASW, Motion Smoothing, VD's Space Warp: they reproject a picture
  that is already temporally filtered).

Add these to `notes/headset-checklist.md` when the stage exists.

### 5.9 Object motion (later, if 5.8 shows the trails matter)

- **The player's arms and gun:** arm IK (`engine/BonePose`) knows each written bone's transform this frame and last.
  Rendering per-bone vectors needs the mesh: a second draw of the first-person mesh's skinned vertices into the vector
  target with both bone palettes, a velocity draw of our own. That means hooking its draw call in the foreground or
  world pass and replaying it with another shader. Days of work, **[verify]** the mesh's draw can be found (DrawReplay
  already identifies the eye's draws).
- **UE3's own velocity pass:** `MotionBlur True` with the blur's application skipped. UE3's SystemSettings has
  `MotionBlurSkinning` for skinned velocity **[verify]** that LE1-3 kept it.
  - On ME2 and ME3 each eye has its own view state (research/sequel-render-levers.md), so the previous view-projection
    could be the same eye's. A real candidate there **[verify]**.
  - On ME1 one view state serves both eyes, and the replay would need the previous matrices substituted too.
  - The blur's own cost and its stereo smear (research/35 attempt 49) must be kept out.

### 5.10 Order and estimate

| Step | Work | Runs |
|---|---|---|
| 5.2 jitter seam, core + tests, ME1 and the sequels' shared header | 1 lane-day | 1 (`jitterOnly` check, ME1) |
| 5.3 camera vectors + FSR depth pass (research/82 7.2: ME1 1, sequels 0.5) | 1.5 lane-days | 1 |
| 5.4 history epochs | 0.5 lane-day | — |
| 5.5 + 5.6 FSR 2.2.1 DX11 stage on ME1, WARP test, preview | 3-4 lane-days | 2-3 (5.8's list) |
| 5.7 ME2 | 1-1.5 lane-days | 1-2 |
| 5.7 ME3 (after its HUD panel and acceptance) | 1-1.5 lane-days | 1-2 |
| 5.9 object motion | 2-5 lane-days, [verify] feasibility first | 2 |
| Moving to FSR 3.1 (route B or D) | 1-2 (B, once its licence is clear) or 5-8 (D) lane-days | 1-2 |

About 8-10 lane-days for the trilogy with route A, before object motion. **The groundwork (the first three rows, 3
lane-days) is shared with research/82** and worth doing first only if one of the two stages is wanted.

## 6. Risks, ranked

1. **Ghosting on what moves:** the hands and gun (always in view), characters, ragdolls, particles. Camera-only vectors
   don't cover them. The reactive mask trades AA away there, and real object motion is days and partly [verify].
2. **The two eyes disagreeing:** binocular shimmer, or one eye's bug (MSFS's and BeamNG's right-eye reports). Worst on
   ME1, whose right eye is a replay with substituted matrices.
3. **Little performance gain:** the render thread is the limit on the owner's machine on all three games, and FSR's own
   1-1.5 ms (more on D3D11) eats the GPU saving. The case rests on image quality.
4. **The D3D11 backend:** route A is AMD's but old (2.2.1) with known problems (OptiScaler's footnote). Route B's licence is
   unclear. Route C adds a second device on a SINGLETHREADED one.
5. **Post-tonemap LDR input:** weaker highlight and shading-change handling than AMD intends; ME2's gameplay DOF must stay
   off.
6. **Jitter bookkeeping:** a frame rendered with one jitter and dispatched with another smears. The game/render thread
   lag, Halcyon's held pairs, ME2's no-op pass-1 Draws and third renders, and ME1's one-Draw fallback each need their
   rule. A miss must reset, never guess.
7. **VRAM:** 0.4-0.85 GB for two contexts, a concern on 8 GB cards.
8. **State leaks:** FSR's compute dispatches on the game's immediate context. A missed restore breaks the next engine
   frame (the guard, SEH, and the WARP test's state check).
9. **Interaction with the runtime's reprojection** (ASW, Space Warp): unknown until the headset.

## 7. Downloads (none made; each needs the owner's yes)

| What | Where | Size | Licence | For |
|---|---|---|---|---|
| FidelityFX-FSR2 source at tag v2.2.1 | github.com/GPUOpen-Effects/FidelityFX-FSR2 (tag zip or a shallow clone) | [verify] (the repo holds samples and media; the API source alone is small) | MIT (AMD 2022-2023) | Route A: the FSR 2.2.1 API and shaders |
| `0001-fsr-2.2-dx11-backend.patch` | github.com/GPUOpen-Effects/FidelityFX-FSR2-Unity-URP, `src/patch/` | over 10 MB (WebFetch's limit refused it) | MIT (the repository's; the patch's own header [verify]) | Route A: AMD's D3D11 backend |
| Only if the build needs it: AMD's FidelityFX shader compiler `FidelityFX_SC.exe` (in the FSR2 repo's tools) | the same repository | — | [verify]; a closed binary run at build time: ask the owner, or use FXC instead | Compiling permutations |
| Later, route B: `MapleHinata/FidelityFX-SDK`, branch `release-FSR3-3.1.2-DX11-Native-API`, after metarutaiga's licence is known | GitHub | [verify] | MIT on AMD's code; metarutaiga's additions **unknown** | FSR 3.1 on D3D11 |
| Later, route C: AMD FSR SDK 2.4.0 package (signed DLLs) | github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK releases | [verify] | MIT (source); the DLLs' terms [verify] | FSR 3.1.6 or FSR 4 over a D3D12 bridge |
| Nothing for the groundwork (5.2-5.4) | — | — | — | Windows SDK only |

To read only, no download: OptiScaler (GPL-3.0; its FSR 2.2.1 DX11 fixes) and Skyrim Community Shaders (GPL-3.0-or-later
with exceptions; `src/Features/Upscaling/FidelityFX.cpp`, its VR handling). Both may be read and adapted with their notices
(`NOTICE.md`, the file's SPDX line becomes GPL-3.0-only).

## 8. Motion vectors on their own: what they would buy (2026-11-21, the owner's question)

The owner asked whether the motion-vector groundwork (5.2 here, research/82 section 7.2) is worth building for general
performance, or only for temporal upscalers. **On their own, motion vectors make nothing faster:** they only pay through
something that consumes them.

| Consumer | What it would do for MEVR | Available |
|---|---|---|
| A temporal upscaler or anti-aliasing (FSR 2/3 here, a future DLSS-NR stage, research/82) | Mostly picture quality (edges, shimmer). On the owner's RTX 4090 about break-even on frame time (section 4: every game is render-thread bound), a small GPU gain on mid-range cards. | Buildable, 8-10 lane-days with the ghosting risk (sections 5, 6) |
| Application SpaceWarp (`XR_FB_space_warp`: the app renders every other frame, the runtime synthesizes the rest from the app's motion vectors and depth) | **The one real performance case:** half the rendered frames also relieves the render thread, the actual limit. | **[verify] on PC.** Meta documents it for Quest standalone apps (Android, Vulkan: [Meta's AppSW guide](https://developer.oculus.com/documentation/native/android/mobile-asw), [Unity's](https://docs.unity3d.com/Manual/xr-graphics-spacewarp.html)); nothing found shows Meta's PC runtime over Link, VDXR or SteamVR exposing it to PC apps. VDXR's source (read for research/78) has no `space_warp` in `instance.cpp` or `frame.cpp`. |
| The runtimes' own reprojection (Link's ASW, Virtual Desktop's Space Warp, SteamVR's Motion Smoothing) | Already fed by the per-eye depth (research/78, 80) | They take no app motion vectors; they estimate motion themselves |

**Decision (recommended to the owner, 2026-11-21): don't build the vectors yet.** The cheap test first: log, at instance
creation in each renderer, whether the runtime lists `XR_FB_space_warp` (Halcyon's instance code already enumerates the
runtime's extensions for the HP controller and depth extensions). The owner's next sessions on Link and Virtual Desktop
answer it.
- **Listed by Link or VDXR:** the vectors become a performance feature (half-rate rendering through application space warp).
  Research it properly then: the extension's inputs (motion-vector and depth swapchains, formats, the reference spaces), the
  game running its simulation at full rate while rendering at half, and what that does to our Present-driven host.
- **Not listed:** the vectors matter only if the owner later wants FSR 2 or DLSS-NR for picture quality (sections 5-6,
  research/82).

## 9. FSR 4 (the ML upscaler) for MEVR (2026-11-23, the owner's question)

Desk research only (AMD's pages, read 2026-11-23); nothing downloaded. Asked after research/87 measured the shimmer FSR 1's
sharpening adds and what only more samples per pixel fix (sub-pixel geometry, alpha-tested leaves).

**What it is now** (AMD FSR SDK 2.4 "Redstone", FSR Upscaling 4.1.2, the [manual](https://gpuopen.com/manuals/fsr_sdk/techniques/super-resolution-ml/)
and the [2.4 article](https://gpuopen.com/learn/amd-fsr-sdk-2-4-rx-6000-ryzen-apus/)):

| Point | What AMD says | For us |
|---|---|---|
| Hardware | "AMD Radeon RX 9000, 7000, and 6000 Series discrete GPUs" and some Ryzen AI APUs; RX 6000 and the APUs run an INT8 model, chosen automatically. No NVIDIA or Intel. "FSR 3.1.6 is the analytical upscaler used where ML-based ... FSR Upscaling 4.1 is unavailable." | **Not on the owner's RTX 4090**, nor any NVIDIA card, officially. The community runs a leaked INT8 build on NVIDIA through OptiScaler: as with the patched DLSS-NR model (research/82), never ours to ship, recommend or rely on. |
| API | DirectX 12 with Shader Model 6.6 (Agility SDK 1.4.9+), or Vulkan; nothing for DX11 | Route C only: a private D3D12 device bridged to the game's D3D11 (research/82 section 7.4, shared) |
| Integration | "requires integration using the AMD FSR API and use of the signed binary distribution" (`amd_fidelityfx_loader.dll` plus effect DLLs, shippable "together in a subfolder") | One integration gives FSR 4 on AMD's RX 6000-9000 and FSR 3.1.6 everywhere else (NVIDIA included), through the same API |
| Inputs | Colour (linear, or `FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE`), depth, motion vectors, jitter, optional exposure; "FSR4 no longer requires ... a Reactive mask or a Transparency and Composition mask"; reset on cuts | The same temporal groundwork as sections 5.2-5.4 (jitter seam, camera vectors, history epochs); our post-tonemap LDR colour through the non-linear flag. Better at what camera-only vectors miss than FSR 2/3 is the claim [verify: our hands and gun] |
| Cost | Performance mode at 4K: RX 9070 XT 1.32 ms, RX 7900 XTX (INT8) 3.07 ms; RX 6600 (INT8) 2.18 ms at 1080p. Memory 318 MB at 4K | Two eyes at about 2688x2880 (0.93 of 4K each): about **2.5 ms** a frame on a 9070 XT, about **5.7 ms** on a 7900 XTX, far more on RX 6000: of a 11.1 ms frame at 90 Hz. Worth it only on RX 9000 [inference: scaled by pixels] |
| Stereo, VR | Nothing on either page | One context per eye, as section 3 |
| Licence | The binaries: "install, reproduce, copy and distribute copies of the Software, in binary form only" with AMD's notice kept; "No reverse engineering, decompilation, or disassembly" ([licence page](https://gpuopen.com/manuals/fsr_sdk/license/), no licence name) | Shipping AMD's closed DLLs beside a GPL-3.0 program: the same question as NVIDIA's DLLs (research/82 section 6): **[verify]**, the owner's call, before any release |

**Verdict: not now; it rides on the FSR 3.1 route if that is ever built.**
- **We can't develop or test it:** no AMD GPU on the dev machine. On the 4090 the same integration runs FSR 3.1.6 only.
- **Its cost at VR sizes** (2.5 ms on the fastest AMD card, two eyes) is a fifth of the frame; on RX 6000-7000 more.
- **Its inputs are our missing temporal groundwork**, the same as FSR 2/3 and DLSS: jitter, motion vectors, history (sections 5.2-5.4).
- **The build order if temporal AA is wanted:** groundwork (3 lane-days), the D3D12 bridge (research/82, 1-1.5), the FSR API with
  two contexts (2-3), judged on the 4090 with FSR 3.1.6; FSR 4 then comes for AMD RX 9000 owners with no extra code, checked
  only by someone with such a card. Route A (FSR 2.2.1 on D3D11, section 1.2) needs no bridge but can never reach FSR 4.

## Sources

Read 2026-11-21:

- **AMD:**
  - https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK (README: FSR SDK 2.4.0 "Redstone", component versions, MIT
    line, DX12 or Vulkan);
  - https://gpuopen.com/manuals/fsr_sdk/whats-new/version_1_1/ ("Custom backends are no longer supported");
  - https://gpuopen.com/manuals/fidelityfx_sdk/techniques/super-resolution-upscaler/ (FSR 3.1: CS_6_2, modes, memory,
    jitter, typed UAV loads);
  - https://github.com/GPUOpen-Effects/FidelityFX-FSR2 (README: backends, inputs, placement, jitter, mip bias, memory and
    performance tables);
  - https://raw.githubusercontent.com/GPUOpen-Effects/FidelityFX-FSR2/v2.2.1/src/ffx-fsr2-api/ffx_fsr2_interface.h (the
    backend interface);
  - https://gpuopen.com/learn/fsr2-for-unity-urp-dx11/ and https://github.com/GPUOpen-Effects/FidelityFX-FSR2-Unity-URP
    (the DX11 patch; `src/fsr2_gfx_device_dx11.cpp` read online);
  - https://gpuopen.com/learn/ue-fsr3/ (the UE plugin: no VR mention).
- **Community:**
  - https://github.com/optiscaler/OptiScaler (README: DX11 paths, the 10% penalty, licence GPL-3.0);
  - https://www.nexusmods.com/site/mods/986?tab=logs (OptiScaler's changelog: MapleHinata's native DX11 FSR 3.1.1 backend);
  - https://github.com/metarutaiga/FidelityFX-SDK-DX11;
  - https://github.com/MapleHinata/FidelityFX-SDK;
  - https://github.com/doodlum/skyrim-community-shaders (`src/Features/Upscaling/`, `FidelityFX.cpp` read online; licence
    from its README via search) and https://github.com/community-shaders/skyrim-community-shaders/pull/1514.
- **VR reports:**
  - https://documentation.beamng.com/modding/postfx/upscaling/;
  - https://beamng.com/threads/fixes-for-vr-on-0-40-fsr-dlss-xess-now-working-in-vr.112060/;
  - https://forums.flightsimulator.com/t/fsr2-issue-only-in-right-eye/549218.
- **Ours:**
  - research/22, 27 (section 9), 30, 32, 37, 60, 78, 80, 82, sequel-render-levers.md;
  - `src/halcyon/MevrMetricView.h` (`WriteEyeFrustum`), `src/halcyon/le1/render_hook.cpp` (`WriteMetricFrustumRawSEH`,
    `RecordPass1View`), `src/plugin/RenderLevers.cpp` (`SynthesiseSecondView`), `src/plugin/Upscale.hpp`,
    `src/core/vr/Upscale.hpp`, `src/core/vr/ScreenMatrix.hpp`.
