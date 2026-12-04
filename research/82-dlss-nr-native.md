<!-- SPDX-License-Identifier: MIT -->
# 82. A native DLSS 5 neural rendering (DLSS-NR) stage: is there a legitimate path? (blocker list and groundwork)

**December 4 follow-up.** The signed Remix NR model is available locally. MEVR’s D3D12 discovery probe returned `0xBAD0000C` on the RTX 4090 with driver 591.86. The two native Miranda reference captures and the remaining visual gates are in [research 116](116-dlss-super-resolution-and-foveation.md#miranda-in-me2-and-me3--dlss-5-appearance-comparison).

2026-11-21, lane NR1. Desk research only: public web pages, NVIDIA's public GitHub repositories read file by file through
GitHub's web API (nothing cloned, no SDK, package, DLL or model downloaded), and our own code. Nothing run, nothing built.
Follows [research/77](77-dlss5-neural-rendering.md) (what DLSS-NR is, the community projects, section 5's design sketch,
section 6's measurements) and the per-eye depth of [research/78](78-depth-layer.md) and [research/80](80-depth-layer-sequels.md).

**The owner's request:** a development-only stage, off by default, that loads an `nvngx_dlssnr.dll` the player supplies
(NVIDIA's official one on RTX 50; on RTX 20/30/40 a community-patched one the player fetches). MEVR never ships, links or
names a download source for NVIDIA's files.

**The line we hold:** we never bypass, spoof or defeat NVIDIA's access controls. We never reverse-engineer NVIDIA's
binaries (CLAUDE.md: closed binaries are never disassembled or decompiled). We never use headers NVIDIA hasn't published
under terms we can accept. We call the model only the way NVIDIA's own published integrations call it.

## 0. Verdict: no-go today

**No legitimate path exists on 2026-11-21.** NVIDIA's staff say the DLSS 5 SDK is not public and there is no evaluation
licence (section 1.3). The one public integration, RTX Remix, calls the model under Remix's own identity. A custom project
that copies its route is refused by the runtime (section 2.4). Every community route either names a module so that it
passes the model's caller check, or uses a modified NVIDIA binary (section 3).

What would unblock it, what we can build now so the stage drops in later, and the estimate are in sections 6 to 8.

## 1. Is there a published API? (question 1)

### 1.1 Streamline (github.com/NVIDIA-RTX/Streamline, MIT for the open parts)

- **Releases:** v2.14.1 (2026-09-08) and v2.14.16 (2026-10-16, "Bug Fixes & Stability Improvements") are the newest.
- **The changelog for 2.14.0 says:** "Added support for DLSS 3D-Guided Neural Rendering with a new plugin: `sl.dlss_nr`."
- **What the public tree holds for it** (main, read 2026-11-21):
  - `include/sl_core_types.h`: `constexpr Feature kFeatureDLSS_NR = 1004;` and three buffer types, `kBufferTypeUpliftInputColor`
    (70), `kBufferTypeUpliftOutputColor` (71, "May alias kBufferTypeUpliftInputColor (in-place uplift)") and
    `kBufferTypeUpliftControlMask` (72, "4-channel control mask consumed by uplift passes").
  - `include/sl_helpers.h`: the feature's name string `"dlss_nr"`.
  - `source/plugins/sl.common/commonEntry.cpp`: tagging treats `kBufferTypeUpliftOutputColor` as a written resource.
- **What it lacks:**
  - There is no `sl_dlss_nr.h`. `include/` has `sl_dlss.h`, `sl_dlss_d.h` and `sl_dlss_g.h`, but nothing for NR.
  - There is no `source/plugins/sl.dlss_nr`. The open plugins are common, deepdvc, directsr, dlss, dlss_d, imgui, nis,
    pcl, reflex and template. DLSS-G and DLSS-NR are closed, signed binaries.
  - There is no programming guide in `docs/`. It has guides for DLSS, DLSS-G, DLSS-RR, DeepDVC, DirectSR, NIS, PCL and
    Reflex.
- **The forum confirms it for the 2.14.1 package:** a developer found the feature ID and the changelog entry but "no
  neural-rendering plugin implementation, feature-specific header, or integration guide" (thread 384226). Whether the
  2.14.16 zip adds the header is **[verify]**: it needs the zip itself (276 MB, an owner-approved download, section 9).
  Nothing in the public tree's history or release notes suggests it does.

### 1.2 The DLSS SDK (github.com/NVIDIA/DLSS: NGX)

- **The newest tag is v310.9.16.** Its `include/` has the DLSS, DLSS-D (RR) and DLSS-G definitions and helpers for CUDA,
  D3D and Vulkan.
- **It has no NR file:** no `nvsdk_ngx_defs_dlssnr.h` and no `nvsdk_ngx_helpers_dlssnr_*.h`.
- **Its licence is the "NVIDIA RTX SDKs LICENSE", not an open-source licence.** The clauses that matter to a GPL-3.0
  project:
  - **4.e** "You may not use the SDK in any manner that would cause it to become subject to an open source software
    license", with the GPL's conditions as the examples.
  - **4.d** no bypassing or circumventing "any technical limitation ... or authentication mechanism".
  - **4.a** no reverse engineering.
  - **Supplement 1:** NVIDIA GPUs only.
  - **Supplement 4:** notify NVIDIA before a commercial release.
  - **Supplement 6.b:** NVIDIA's marks on the splash screen and in the credits.

  Research/22 flagged this for DLSS in general. It applies to any NGX path, NR or not (section 5).

### 1.3 NVIDIA's own statements

- **Developer forum, thread 382731** ("Official DLSS 5 Neural Rendering plugin access for Unreal Engine 5.8.2"). The
  replies are by Markus Holtmanns (`MarkusHoHo`), whose profile is staff, moderator and administrator.
  - **2026-11-09:** "The DLSS 5 SDK is not available for public access yet." There is no evaluation licence or preview
    release. DLSS 5 work is in "close cooperation with developer partners only". Announcements will come through NVIDIA's
    pages and the DLSS Notify Me form.
  - **2026-11-20:** "We want to get the official version just right before passing it out to everyone." He doubts "it
    will be another year of wait."
- **GeForce news, 2026-11-05** (Hogwarts Legacy, War Thunder, Where Winds Meet): developers get the models through "the
  DLSS 5 SDK", with no date, download or access route.
- **Every custom-engine request is unanswered** (read 2026-11-21):

  | Thread | Date | Subject |
  |---|---|---|
  | 384226 | 2026-09-24 | A D3D11 engine |
  | 386937 | 2026-10-26 | D3D12, the PlatformError report (section 2.4) |
  | — | 2026-10-27 | A custom D3D11 engine "already using DLSS 4 via NGX" |
  | — | 2026-10-30 | A custom D3D12 online game |
  | — | 2026-11-04 | "native Direct3D 11 in a custom game engine?" |
  | 388149 | 2026-11-06 | MGEN VR, native D3D12; asks about the "permitted use of the Remix-distributed model outside Remix" |

**Answer to question 1:**
- **Not for us.** Streamline publishes the feature ID and the buffer tags, but no header, plugin, guide or terms.
- **NGX publishes nothing for NR.** The only definitions in public use come from RTX Remix's build packages (section 2.2).

## 2. RTX Remix (question 2)

### 2.1 What is public, and its licence

- **The repository:** github.com/NVIDIAGameWorks/dxvk-remix (licence **Zlib**, plus `LICENSE-MIT`). Its tags go up to
  `remix-1.6.1` (and the later `remix-9.x`).
- **Remix 1.6** (release notes 2026-10-23): "DLSS 5 Integration: Integrated DLSS 3D-Guided Neural Rendering and added live
  artistic controls in the Toolkit". The minimum driver was raised to 616.92.
- **The NR glue** is NVIDIA's own source under the MIT text (Copyright NVIDIA 2023-2026):
  - `src/dxvk/rtx_render/rtx_dlss_neural_rendering.{h,cpp}`;
  - the NR parts of `rtx_ngx_wrapper.{h,cpp}`;
  - shader bindings in `composite`/`gbuffer`.
- **We may read this glue and port it into GPL-3.0 code,** keeping NVIDIA's copyright and MIT notice and listing it in
  `NOTICE.md`. What it builds against is another matter (2.2).

### 2.2 Where its NR definitions come from

`rtx_ngx_wrapper.cpp` includes `nvsdk_ngx_defs_dlssnr.h` and `nvsdk_ngx_helpers_dlssnr_vk.h`. Neither is in the git tree.

- **The source:** `packman-external.xml` fetches them at build time as `rtx-remix-ngx_sdk_dlnr` version 2
  (`external/ngx_sdk_dlnr`; `external-build/meson.build`'s `dlnr_root_path`), beside the DLSS SDK's
  `nvsdk_ngx_d.lib`.
- **The package's licence is stated nowhere we could read [verify].** It is not Remix's Zlib/MIT. Its headers are NGX SDK
  files, whose licence is section 1.2's.
- **It has Vulkan helpers only.** Thread 386937 reports "the inspected NR package includes Vulkan helpers but not a D3D
  helper".

### 2.3 The call sequence (Vulkan only; one view; read from the MIT source)

1. `NVSDK_NGX_VULKAN_Init(RtxOptions::applicationId(), logFolder, instance, physicalDevice, device, ..., &featureCommonInfo)`.
   - The identity is **Remix's own DLSS application id, `rtx.applicationId = 102100511`** ("Used to uniquely identify the
     application to DLSS").
   - `featureCommonInfo.PathListInfo` points NGX at the folder the feature DLLs sit in. The model is found by NGX's loader,
     not loaded by Remix.
2. `NVSDK_NGX_VULKAN_GetCapabilityParameters`, then `NVSDK_NGX_Parameter_DLSSNR_NeedsUpdatedDriver`,
   `_MinDriverVersionMajor/Minor`, `_DLSSNR_Available` and `_DLSSNR_FeatureInitResult`.
3. Create:
   - set `NVSDK_NGX_Parameter_DLSSNR_Hint_Render_Preset = NVSDK_NGX_DLSSNR_Hint_Render_Preset_B` ("selects the lightweight
     network independently of the appearance model");
   - then `NGX_VULKAN_CREATE_DLSSNR_EXT1(device, cmd, 1, 1, &feature, params, &NVSDK_NGX_DLSSNR_Create_Params{Width, Height})`,
     the display size;
   - optionally the VRAM statistic through `NVSDK_NGX_Parameter_DLSSNRGetStatsCallback`.
4. Evaluate: `NGX_VULKAN_EVALUATE_DLSSNR_EXT(cmd, feature, params, &NVSDK_NGX_VK_DLSSNR_Eval_Params)`, with:
   - the images: `pInColor`, `pInOutput`, `pInMVec`, `pInDepth` and `pInControlMask`, each with a `...SubrectBase/Size`;
   - `InReset`, and `InDepthInverted = 0`;
   - `InEnabled`, `InIntensity`, `InLocalToneStrength`, `InLocalStructureStrength`, `InStyle` (model A/B/C),
     `InUseAutoMask`, `InMaskBlendMode` (Min with the auto mask, else None) and `InSkinStructureStrength`;
   - `InMVecScaleX/Y = 1` ("Screen-space motion vectors are expressed in render-pixel units");
   - and the jitter through `NVSDK_NGX_Parameter_Jitter_Offset_X/Y`.
5. `NVSDK_NGX_VULKAN_ReleaseFeature`. Any failure turns the feature off for the session (`disableAfterFailure`).

**Remix's defaults:**

| Setting | Default |
|---|---|
| intensity | 1.0 |
| structuralStrength | 0.7 |
| toneStrength | 0.3 |
| model | A |
| useAutoMask | on |
| skinStructureStrength | 0.5 |

**Highlight recovery** is on: it puts the pre-NR HDR back where pixels land in the tone mapper's shoulder, because NR
processes "in the LDR domain". A **volumetric control mask** is also on. **Nothing is per view or stereo:** one feature
at the display size, one evaluation a frame.

### 2.4 Does the model refuse other callers?

- **NVIDIA documents nothing about a caller or application allow-list.**
- **The public evidence says it refuses:**
  - **Thread 386937** (2026-10-26, RTX 5060 Ti, driver 621.01, runtime 310.9.16). The setup:
    - the public DLSS SDK (`nvsdk_ngx_d.lib`, generic API 0x15);
    - Remix's `ngx_sdk_dlnr` v2 definitions;
    - its own ProjectID with engine type CUSTOM.

    What happened:
    - `NVSDK_NGX_D3D12_GetFeatureRequirements` for NGX feature **18** succeeded.
    - `NVSDK_NGX_D3D12_GetScratchBufferSize` returned **PlatformError 0xBAD00002**.
    - Create and Evaluate were never reached.
    - The author saw "a rejection branch tied to the calling module's identity" in his own process.
  - **The community readmes** (section 3) describe a "caller check" that refuses a module whose path lacks `nvngx.dll`.
    They pass it by naming a forwarder so.
- **We will not investigate the mechanism.** That would mean reading NVIDIA's binary, which we don't do. Section 6 lists
  what would decide it.

**Answer to question 2:**
- Remix's source shows the whole contract (calls, inputs, parameters, defaults) under a licence we can port.
- It is Vulkan-only, single-view, and runs under Remix's own application id.
- Its NR headers are a build-time NVIDIA package of unstated licence, and a custom identity on the same route is refused.
- Calling the model as Remix does, with Remix's id, would be impersonating Remix. With our own id it is refused.

## 3. The community integrations (question 3; READMEs and pages only)

| Project | Where its NR interface comes from | How it reaches the model | Verdict for us |
|---|---|---|---|
| nr-bridge (MIT) | NGX `nvsdk_ngx_defs.h`/`_params.h` from the DLSS SDK put in `src/ngx/` by the builder; the NR feature (18) and parameters not sourced | "a tiny forwarder named to satisfy the model's caller check"; error "the model rejected the calling module; the forwarder DLL is missing or renamed" | **Bypass. Must not copy.** |
| DLSS5-Feeder forks + `renodx-dlss5` | Not stated; the add-on is a closed file from the RenoDX Discord | The add-on "detours that D3D12 evaluate and inserts its neural pass" inside a game's own DLSS call; the feeder fakes a DLAA request; "the modified 310.8.Lecram build" / "the modified `nvngx_dlssnr.dll` made for your GPU" | **Hooks a DLSS call and uses a modified NVIDIA binary. Must not copy.** |
| OptiScaler NR forks (wilsjo2, Dagherbou, janblade) | Not stated | The forwarder named so its path contains `nvngx.dll` (their release notes); the newer wilsjo2 build runs NR inside OptiScaler and says a modified model "invalidates its NVIDIA signature" | **Bypass. Must not copy.** |
| uevr-dlss5 (MIT) | wilsjo2's OptiScaler fork | That fork's route; the model "via official NVIDIA SDK sources or community mirrors" | Inherits the bypass |
| VDXR experimental DLSS-NR | Not stated | Ships "the DLSS5 DLL that works RTX 4000"; "unsigned DLL"; "UNSUPPORTED EXPERIMENTAL" | Mechanism undisclosed; nothing to copy |
| Neural-VR (GPL-3.0) | Not stated | "patched model" on RTX 20-40 | Modified binary; nothing to copy |

**None documents a route that NVIDIA publishes.** Where a source is named it is the NGX base headers plus undisclosed NR
definitions. In practice those are Remix's package, or a leaked or modified 310.8 build, which a forum user calls a
"leaked 310.8.0.0 nvngx_dlssnr.dll". **Never copy any of these:**
- forwarders or module naming that satisfies a caller check;
- Remix's application id or any other borrowed identity;
- hooks into another program's DLSS evaluation;
- patched or "made for your GPU" models;
- headers or definitions NVIDIA hasn't published to us under terms.

## 4. Hardware and driver (question 4)

**Officially it is RTX 50 only.** The GeForce news of 2026-11-05 says "all GeForce RTX 50 Series GPUs" and laptops, RTX
Spark and GeForce NOW Ultimate. The launch titles are NBA 2K27 (2026-09-03), Hogwarts Legacy, War Thunder, Where Winds
Meet and Remix 1.6.

**RTX 40 is planned, with no date.** NVIDIA told Notebookcheck (2026-09-05, updated 2026-10-05): "Once the RTX 50 series
is more fully tuned, we plan to work on expanding official support to the GeForce RTX 40 series." RTX 30 and 20 have no
plan.

**The driver:** Remix 1.6 needs 616.92 or newer. The forum's measured run used 621.01. There is no NR-specific minimum
beyond what NGX reports (`DLSSNR_MinDriverVersionMajor/Minor`).

**The official DLL below RTX 50:**
- nr-bridge reports a Turing RTX 2070 Super refused with `FeatureNotSupported`.
- A Nexus guide says the official DLL "refuses to initialise on anything below RTX 50".
- No exact result code has been published for an RTX 40 card **[verify]**, and NGX's `DLSSNR_Available`/`FeatureInitResult`
  would say.
- The owner's RTX 4090 therefore has no official model today.
- **A patched model removes a technical limitation in an NVIDIA binary.** RTX SDK licence 4.d forbids its licensees to
  circumvent one. MEVR can't build a code path for it.
- **The question is moot anyway:** even the official model on an RTX 50 refuses our identity (section 2.4).

## 5. The licence position for a GPL-3.0 project

- **Streamline's open parts:** MIT (`license.txt`). They are compatible.
- **dxvk-remix's NR glue:** MIT/Zlib. It is compatible to read and port.
- **The NGX SDK** (`nvsdk_ngx_d.lib`, the headers, the NR headers when published): the RTX SDKs licence. Clause 4.e forbids
  using it so that it becomes subject to an open-source licence.
  - Linking it into a GPL-3.0 binary we distribute conflicts with that clause, and with the GPL's own terms for a
    proprietary non-system library.
  - Development builds that are **never distributed** (the owner's machine) raise no GPL distribution question. They still
    need the SDK's terms accepted by whoever downloads it.
  - A players' build would need NVIDIA's written terms, for example a separate non-GPL helper loaded at run time with
    NVIDIA's permission **[verify with NVIDIA]**. Supplements 4 and 6.b (notification, NVIDIA's marks) would apply too.
- **The model** (`nvngx_dlssnr.dll`): never shipped, linked or pointed to by us. The player's own, found by NGX's loader
  from a folder we name (Remix's `PathListInfo`). The model is not loaded by our code.

## 6. What would unblock it

Any one of these, in order of likelihood:

1. **NVIDIA publishes the DLSS 5 SDK** (MarkusHoHo, 2026-11-20: probably within the year). We need the NR header and
   plugin in Streamline, or the NR NGX definitions with D3D12 or Vulkan helpers in the DLSS SDK, under terms that admit a
   custom project identity. **Check:** a `sl_dlss_nr.h` in `NVIDIA-RTX/Streamline/include`, or `nvsdk_ngx_*dlssnr*` in
   `NVIDIA/DLSS/include`, or an NVIDIA blog post. The release pages can be watched without a download (section 9).
2. **NVIDIA grants MEVR access** as a developer partner, with an application id for MEVR and terms for a GPL-3.0 project
   (section 5). The owner's call whether to ask. A forum request joins seven unanswered ones. The Notify Me form is the
   documented channel.
3. **NVIDIA documents that Remix's `ngx_sdk_dlnr` package may be used by other projects under their own identity**, and
   the runtime admits them. That is not the case today (thread 386937).

**Even then, two things stay open:** RTX 40 support (NVIDIA's "plan to work on expanding"), and stereo. NVIDIA says nothing
on VR. Section 7.6's measurements decide whether two evaluations a frame at our sizes are affordable and agree between
the eyes.

## 7. The design, so the stage drops in (questions 5 and 6)

Everything below works without NVIDIA's files. Steps 7.2-7.4 could be built now. 7.5 waits for section 6.
AMD's temporal upscaler (FSR 2.2/3.1) would share 7.2 and 7.3 and add a per-eye jitter seam: [research/83](83-fsr3-temporal-upscale.md).

### 7.1 Where the stage sits

- **In the one eye-image pipeline:**
  - **LE1:** Halcyon's eye blit seams (`[MEVR] upscale` in `BlitTextureToEyeWithFill`, `MevrBridge::EyeUpscale`,
    `plugin/Upscale`).
  - **The sequels:** `plugin/EyeCopy` (research/27 section 9).
- **Before FSR, at the render size** (0.85 of the eye by default).
- **On the game's SDR colour, before our colour correction and dither.** NR processes in the LDR domain, as Remix's
  highlight recovery comment says, and our colour profile must apply after it, as it does after FSR.
- **Only gameplay eye images of the world projection layer:**
  - On foot, life-size, a fresh pair: the same gate as the depth layer (`vr::depth_layer::Decide`, research/78 section 6),
    which also guarantees the depth is this frame's.
  - Never the 3D cinema screen, flat panels or our quads. In gameplay the UI is on the HUD panel (mode 2), so no UI mask
    is needed.
- **On the render thread inside the Present callback.** The game's device is SINGLETHREADED. All D3D11 work stays there;
  the D3D12 or Vulkan work is submitted from there too.

### 7.2 Camera motion vectors from depth (buildable now, useful alone)

Neither ME LE game writes motion vectors in VR (motion blur is off; research/77 section 3). We make them per eye:
- **The rule (core, unit-tested; `core/vr/CameraMotion`, new):**
  - For each pixel, unproject the eye's depth through this frame's inverse view-projection to a world point.
  - Project it through the same eye's **previous** view-projection.
  - The vector is `previous pixel - current pixel` in render pixels **[verify NGX's sign convention when its header is
    public; Remix passes its own screen-space vectors at scale 1]**.
  - The sky (depth at the far value) gets the rotation-only vector, the point at infinity.
- **The matrices:**
  - Each eye's full GPU view-projection, as it was rendered: mode 2's own frustum (`MevrMetricView` `WriteEyeFrustum` on
    `+0x1D0`), with the depth terms from `+0xD0` (research/78 section 4: LE1 forward-Z, `d = 0.999 (1 - 10/z)`; ME2/ME3
    forward-Z).
  - **LE1, `sharePass 5`:** the replayed right eye's view is synthesised by the host (`MevrBridge::RecordPass1View`), so
    its matrix is the recorded one, not the engine's.
  - **The sequels:** two engine renders a Present, each eye's own (research/80 section 1.1). The pair latch says which
    render is which eye.
  - Kept per eye as "last frame's". `core/vr/ScreenMatrix` already does this kind of algebra (`C x M1`).
- **The pass:** a full-screen pixel shader on the game's device. It reads the depth copy the depth layer already makes
  (`plugin/DepthCapture*`, `Copy`) and writes RG16F at the render size. The shader text goes in core and is checked on
  WARP like `mevr-colour-shader` and `mevr-upscale-shader`.
- **Missing:** characters' and the player's own skinned motion. UE3 has no velocity pass outside motion blur, so the vectors
  are the camera's alone, and that is where NR or any reprojection would smear. A later step could add a per-object
  correction for the player's arms and gun from the bone deltas arm IK already computes. That is not designed here.
- **Why build it now:**
  - It feeds research/77 section 6's temporal-stability measurement, which compares frame to frame along the vectors.
  - It is an input any OpenXR runtime with application space warp would take: `XR_FB_space_warp` takes motion vectors
    plus depth. Whether Meta's PC runtime over Link, VDXR or SteamVR offers it is **[verify]**, `xrEnumerateInstanceExtensionProperties`.
    (2026-11-21: research/83 section 8 weighs the vectors on their own: no performance by themselves; the one performance case
    is application space warp, documented only for Quest standalone apps; the cheap extension check comes first.)
  - And NR needs it.
- **Output:** a snapshot image of the vectors (`<stamp>-left-mvec.png`, `-right-mvec.png`) next to the depth images.

### 7.3 Per-eye history and its resets (buildable now)

- **The rule:** a core rule `vr::neural::History` (unit-tested). One "epoch" per eye; a new epoch means `InReset = 1` on
  the next evaluation. A new epoch begins on:
  - a load (the world not drawn, `render_levers::WorldDrawn`);
  - a camera cut (the depth layer's jump test);
  - a recentre (the host's floor counter);
  - our dips (`TransitionFade`);
  - a mode change out of gameplay and back;
  - a render-size change;
  - a held view;
  - a one-Draw resume on LE1 (`one Draw: ... Halcyon's second Draw resumes`);
  - the first frame after the stage switches on.
- **Both eyes reset together,** so their histories stay paired.
- **Logged** as `neural render: history reset (<reason>)`.

### 7.4 The device bridge (buildable now with a pass-through)

- **The device:** a private device on the game's adapter (same LUID; thread 384236's dual-GPU failure is the warning). The
  first version is D3D12 (`d3d12.h`, `d3d11_4.h` are in the Windows SDK: no download). Remix's published helpers are
  Vulkan. If NVIDIA publishes only Vulkan helpers, the same shared NT handles open in Vulkan
  (`VK_KHR_external_memory_win32`, `VK_KHR_external_semaphore_win32`), so the bridge's interface stays API-neutral.
- **Shared resources:** per eye, colour in, colour out, motion vectors, depth and a control mask, created on the D3D11 side
  with `D3D11_RESOURCE_MISC_SHARED_NTHANDLE`.
- **Synchronisation:**
  - A shared fence (`ID3D11Device5::CreateFence` / `ID3D11DeviceContext4::Signal/Wait`, opened in D3D12) if the game's
    device answers `ID3D11Device5` **[verify]**.
  - Else a keyed mutex. Halcyon's SteamVR path already makes a keyed-mutex shared texture on this device: the
    `xr_session.cpp` sync-texture comment near line 6582.
  - The D3D11 side waits on the D3D12 fence before it reads the output. This is the frame's only CPU-visible stall point
    and is timed.
- **The pass-through:** a D3D12 copy of colour in to colour out. It measures the bridge's own cost and latency at our sizes
  under `perf-probe` (GPU timestamps on both devices, mapped as PerfProbe does) before any model exists.
- **Contention:** two GPU contexts time-slice (research/54 section on inference beside the game). Every NR millisecond adds
  to the frame, so it is judged by total frame time with the stage on and off, not by the model's own timestamps.

### 7.5 The model boundary (waits for section 6)

- **The interface:** a host interface `neural::Backend` with `Available()`, `Create(eye, w, h)`,
  `Evaluate(eye, inputs, settings, reset)` and `Release()`.
- **The null backend** (now) reports "no backend in this build" and the stage stands down.
- **The NGX backend** (later) follows Remix's sequence (section 2.3) through NVIDIA's published D3D12 or Vulkan helpers:
  - **MEVR's own identity** (application id or ProjectID from NVIDIA). Never Remix's.
  - **One feature per eye** at the render size, created together, released together.
  - **The model found by NGX's loader** in the folder `[NeuralRendering] modelDir` names. We never load
    `nvngx_dlssnr.dll` ourselves.
  - **Any NGX failure** turns the stage off for the session with its result code. `FeatureNotSupported` below RTX 50 is the
    expected answer on the owner's 4090 until NVIDIA adds RTX 40.
- **The control mask:** zero (no mask), with the auto mask on as Remix's default. A character mask from the stencil is a
  later option.
- **The build switch:** behind `MEVR_NEURAL_NGX` (default OFF), development builds only. `package-release.ps1` refuses a
  tree with it on (as with LExSDKv2) until section 5 is settled.

### 7.6 Settings, logs, snapshots, measurements

- **Settings:** `[NeuralRendering]` in the shared settings file, file-only, no menu row (development only). Every key goes
  in `SettingsKeys`. Remix's defaults are the starting values, all [verify] in the headset.

  | Key | Default | Meaning |
  |---|---|---|
  | `on` | 0 | The stage |
  | `vectors` | 0 | 7.2 alone, without the stage |
  | `bridge` | 0 | 7.4's pass-through |
  | `modelDir` | empty | The folder NGX searches |
  | `model` | A | A / B / C |
  | `intensity` | 1.0 | — |
  | `structure` | 0.7 | — |
  | `tone` | 0.3 | — |
  | `autoMask` | 1 | — |
  | `skin` | 0.5 | — |
  | `preset` | B | The lightweight network |

- **Logs:** `neural render:` for the backend, its result codes, VRAM if reported, history resets, and the cost every 10 s
  as the upscale line does.
- **Snapshots:** `"neuralRender"` in the JSON. Per eye `-nr-in.png`, `-nr-out.png` and `-mvec.png`.
- **The measurements** are research/77 section 6's, with their tools:
  1. The GPU and frame cost at Eden Prime's heavy cell under a replay (`perf-probe`).
  2. Eye agreement: one eye reprojected onto the other by depth, NR on against off (`tools/stereo-check.py`, `eye-diff`).
  3. Temporal stability under a replayed look recording (`make-look-recording.py`), along 7.2's vectors.
  4. The look, the owner's call.
- **Steps 1 and 3 can run now** for the bridge and the vectors. Steps 2 and 4 need a backend.

### 7.7 Per game

| | Colour seam | Depth | Previous matrices | Notes |
|---|---|---|---|---|
| ME1 | Halcyon's eye blit (`plugin/Upscale` seam) | `DepthCaptureLe1` (one render + replay) | Left: the engine's; right: the host's recorded pass-1 view | Replay right eye: the vectors from the recorded view; check the replayed eye's depth against its colour (research/78 section 3) |
| ME2 | `plugin/EyeCopy` (8-bit by `hdrDisplay = -1`) | `DepthCaptureSequel` (two renders, the pair latch) | Each render's own | The left colour is a backbuffer snapshot from a later pass (research/80 1.2): the vectors must use the render it came from |
| ME3 | `plugin/EyeCopy` | `DepthCaptureSequel` (DEP5) | Each render's own | The renderer is still a candidate; its taller target's source rect (research/80 4.3) |

## 8. Estimate

| Step | Work | Needs |
|---|---|---|
| 7.2 Camera motion vectors (core + shader + WARP test + snapshots), ME1 | 1 lane-day; plus 1 fake-headset run (a replayed walk, the vectors checked against the replay's head motion) | Nothing to download |
| 7.2 on ME2/ME3 | 0.5 lane-day after ME1 | — |
| 7.3 History epochs | 0.5 lane-day (core + tests + logs) | — |
| 7.4 Bridge with pass-through, cost measured | 1-1.5 lane-days; 1 run | Nothing (Windows SDK) |
| 7.5 NGX backend + 7.6 measurements | 1-2 lane-days once NVIDIA's files and terms exist; 2-3 runs | Section 9's downloads, an RTX 50 (or NVIDIA's RTX 40 release) |

**Recommendation:**
- **Build 7.2 and 7.3 only if the owner wants the motion vectors for their own sake** (the stability measurement, a
  possible space warp, the later NR). They cost about 1.5 lane-days.
- **Park 7.4 and 7.5** until section 6's first condition is met. Without a model the bridge measures only itself.
- **Recheck** the Streamline and DLSS release pages and thread 382731 at each MEVR release.

## 9. Downloads

**None are needed for this note, or for 7.2-7.4.** When section 6 is met, these would need the owner's approval:

| What | Where | Licence | For |
|---|---|---|---|
| Streamline SDK 2.14.16 zip (276 MB), or the first release with `sl_dlss_nr.h` | github.com/NVIDIA-RTX/Streamline releases | MIT (open parts); closed plugins under NVIDIA's terms [verify in the zip] | Answers 1.1's [verify] (is there an NR header in the package?); a Streamline route |
| NVIDIA DLSS SDK (NGX), the release with NR | github.com/NVIDIA/DLSS | NVIDIA RTX SDKs License (section 1.2; 4.e conflicts with distributing GPL builds) | `nvsdk_ngx_d.lib` and the NR definitions and D3D12/Vulkan helpers |
| An application id / ProjectID for MEVR and written terms | NVIDIA developer relations | — | Section 6.2 |
| Vulkan headers (only if NR comes as Vulkan-only) | KhronosGroup/Vulkan-Headers | Apache-2.0 OR MIT | The Vulkan side of 7.4 |
| `nvngx_dlssnr.dll` | The player's own install of an NR title or Remix 1.6, put in `modelDir` by the player | NVIDIA's | Never ours, never linked from us |

**Not to download:**
- Remix's `rtx-remix-ngx_sdk_dlnr` package. Its licence is unstated, it has no D3D helpers, and it doesn't admit a custom
  identity (thread 386937).
- Any community-modified or "leaked" model.

## Sources

Read 2026-11-21:

- **Streamline:**
  - https://github.com/NVIDIA-RTX/Streamline: `changelog.txt`, `include/` (`sl_core_types.h`, `sl_helpers.h`),
    `source/plugins/`, `docs/`, `license.txt`;
  - the v2.14.1 and v2.14.16 release pages.
- **DLSS SDK:** https://github.com/NVIDIA/DLSS: `include/`, `LICENSE.txt` (NVIDIA RTX SDKs License), tag v310.9.16.
- **RTX Remix runtime:**
  - https://github.com/NVIDIAGameWorks/dxvk-remix: `src/dxvk/rtx_render/rtx_dlss_neural_rendering.{h,cpp}`,
    `rtx_ngx_wrapper.cpp`, `rtx_options.h` (`applicationId`), `packman-external.xml`, `external-build/meson.build`, the
    licence fields;
  - the release notes: https://docs.omniverse.nvidia.com/kit/docs/rtx_remix/latest/docs/changelog/remix-releasenotes.html.
- **NVIDIA developer forum:**
  - https://forums.developer.nvidia.com/t/official-dlss-5-neural-rendering-plugin-access-for-unreal-engine-5-8-2/382731
    (staff replies of 2026-11-09 and 2026-11-20);
  - https://forums.developer.nvidia.com/t/dlss-neural-rendering-d3d12-requirements-succeed-scratch-returns-platformerror-with-the-public-sdk-and-an-own-custom-project/386937;
  - https://forums.developer.nvidia.com/t/dlss-5-neural-rendering-sdk-access-for-a-custom-windows-engine/384226;
  - https://forums.developer.nvidia.com/t/official-dlss-5-neural-rendering-sdk-access-for-mgen-vr-native-d3d12/388149;
  - https://forums.developer.nvidia.com/t/ngx-d3d12-init-fails-with-0xbad00001-no-matching-adapter-found-on-dual-rtx-system-all-luids-verified-correct/384236.
- **NVIDIA:**
  - https://www.nvidia.com/en-us/geforce/news/hogwarts-legacy-war-thunder-dlss-5-3d-guided-neural-rendering/ (2026-11-05);
  - Notebookcheck's report of NVIDIA's RTX 40 statement:
    https://www.notebookcheck.net/Nvidia-confirms-DLSS-5-is-coming-to-RTX-40-series-GPUs-but-Ada-Lovelace-owners-have-no-release-date-yet.1388828.0.html.
- **Community (readmes and release notes only):**
  - https://github.com/lowpoplabs/nr-bridge;
  - https://github.com/jlrouzies-fr/DLSS5-Feeder;
  - https://github.com/eregnier/uevr-dlss5;
  - https://github.com/wilsjo2/OptiScaler-DLSSNR-PreSR-Multipass (INSTALL-DLSSNR.md);
  - https://github.com/Dagherbou/OptiScaler_DLSSNR/releases;
  - https://github.com/mbucchia/VirtualDesktop-OpenXR/wiki/Experimental-DLSS%E2%80%90NR-Build;
  - https://www.nexusmods.com/stellarblade/mods/3706.
