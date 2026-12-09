<!-- SPDX-License-Identifier: MIT -->
# Render one eye, synthesize the other: external research for ME2's AFW (2026-12-08)

Scope: how to make "render one eye, synthesize the other" save **CPU render-thread time while the head moves** on
PS VR2 (SteamVR, 90/120 Hz), for ME2's AFW experiment (menu "Experimental Hybrid Stereo", internal mode 4). Facts about
our own AFW are from the brief and from `docs/systems/stereo-and-image.md` / `research/78-metric-stereo-multiview.md` in
the repository; everything else carries a URL. **[unconfirmed]** marks what I could not check at a primary source.

Licence notes for anyone acting on this: OFXR-BRIDGE (below) is **GPL-3.0**, so its notes and shaders may be read and
adapted under the project's GPL rules (NOTICE.md, GPL SPDX line). PureDark's `PDAFWPlugin.dll` is a closed binary: never
download, run or disassemble it; its public release notes are fair game. UEVR stays "read docs/issues only" per the
project rules. I downloaded only OFXR's README and `docs/*.md` (text) into a temporary folder.

---

## What "version 4 beta" most likely means

**Most likely: PureDark's "AFW: Alternate Frame Warping", released as numbered betas, "v1.0-beta.4" among them.**
Confidence: moderate-high that an external release is meant, because it has the *same name* as our experiment.

- PureDark ships "**AFW: Alternate Frame Warping** ... a new rendering method that can probably boost the performance in
  VR for about 60-80%" as GitHub releases of his REFramework fork (RE9 AFW v1.0-beta.1 ... beta.6, 2026-03-29 to
  2026-07-09, beta.4 on **2026-04-28**; PRAGMATA AFW beta.1 2026-05-19) and of his UEVR fork (UEVR AFW v1.0-beta.1 ...
  beta.6, 2026-07-09 to 2026-08-13, beta.4 on **2026-07-19**). Every release is labelled beta.
  Sources: https://github.com/PureDark/REFramework/releases , https://github.com/PureDark/UEVR/releases (tags
  `RE9_AFW_v1.0-beta.4`, `UEVR_AFW_v1.0-beta.4`; release list read through the public GitHub API).
- Its release notes (same pages): the engine keeps its full frame rate ("AFW is supposed to replace Motion
  smoothing/ASW/SSW without halving the engine fps ... feels like real 90 fps and not 45 fps"), needs DLSS/DLAA (it uses
  the game's depth and velocity buffer), DX12 only on UEVR, ~500 MB extra VRAM, "Always tick the Ghosting Fix" (UEVR's
  per-eye view states), and lists first-person arm/weapon double vision fixed per game by profile scripts. Beta.4's own
  changelog: "Fixed white specks", crash fixes (UEVR); smearing UI, volumetric fog toggle, quad-view foveation (RE9).
  The latest is beta.6 (UEVR 2026-08-13: "shading rate option for Combined Warping").
- **Second candidate, one week old: OFXR-BRIDGE v0.4.0, "beta"** (GPL-3.0, released **2026-12-01**,
  https://github.com/tig3rmast3r/OFXR-Bridge/releases/tag/v0.4.0 ). It is an OpenXR API layer that adds frame
  generation and **stereo reconstruction of the eye that alternate-eye mods skip**: its own "OSR" (OFXR Stereo
  Reconstruction) and PureDark's AFW as a provider. 0.4.0 added OSR for UEVR's Alternating/AFR mode and "4X AER frame
  generation". README: https://github.com/tig3rmast3r/OFXR-Bridge . If the owner read "version 0.4 beta" this is it.
- Checked and **not** a match: Luke Ross's R.E.A.L. VR (versions are v17-v26, rendering tech "AER v2" since March 2023,
  https://mixed-news.com/en/real-vr-mod-dlss-ray-reconstruction/ , https://oneup03.github.io/VRto3D/wiki/Luke-Ross-RealVR-Mods ;
  no "AER v3/v4" found); praydog's UEVR (last tag 1.05, 2024-11-16); Virtual Desktop (1.34.x); OpenXR Toolkit (1.3.2,
  2023, discontinued); NVIDIA Reflex 2 Frame Warp (announced 2025-01-06, still unshipped as of late July 2026,
  https://hwbusters.com/news/nvidia-reflex-2-is-18-months-old-and-still-hasnt-shipped/ ); DLSS 4 MFG (no VR output:
  Luke Ross, "frame generation doesn't take VR headsets into account, at all", mixed-news link above); Halcyon's ME
  trilogy mod (Nexus mod 3397 "Version 1", 2026-08-23, https://www.nexusmods.com/masseffectlegendaryedition/mods/3397 ;
  GitHub releases dated 2026-11-07, no version number, https://github.com/jrush64/MassEffect2-VR/releases ).
- A trap worth naming: in **Halcyon's ME2** ini, `Mode=4` is **Stereo (SFR)**, not AFW
  (`reference/MassEffect2-VR/release/MELE2-VR.bat`: "0 = Mono 2 = AER 3 = DIBR 4 = Stereo (SFR)"). If the owner saw
  "mode 4" in a Halcyon context, it means ordinary stereo.

---

## 1. Stereo reprojection to save the second eye

| Technique | Saves | Moving head | Near geometry | Disocclusions | Transparent / specular | HUD | Visible artifacts |
|---|---|---|---|---|---|---|---|
| Meta Stereo Shading Reprojection (2017) | **GPU pixel shading only**; still a depth pass (draw calls) for eye 2 | same-frame, unaffected | not special-cased | depth-equality test, invalid pixels re-shaded natively | per-material opt-out (water, mirrors, POM) | n/a | edge ghosting, handled by conservative 3-tap closest-depth filter |
| Meta Hybrid Mono (UE4/Unity) | draw calls (Unity: 10,846 -> 8,583) and pixel work for far content | same-frame | near rendered in stereo | split plane, mono under stereo | transparents rendered in stereo after composite | n/a | seam at split, ~2 px; can be slower with heavy near content |
| Didyk et al. 2010 | one render + warp, "about half the cost" | uses previous frames | n/a | temporal choice of view to cut disocclusions | n/a | n/a | n/a |
| Schollmeyer et al. 2017 (TVCG/IEEE VR) | warp instead of full render | warp-based | adaptive grid | low-pass hole filling | **A-buffer ray casting of transparent fragments** | n/a | n/a |
| YORO (MobiSys 2025) | a whole render pass ("geometrical information and shading") | **same-frame, spatial only** | render < ~0.13 m conventionally; artifacts mainly < 0.5 m | background-side filter, 3-row kernel, ~0.35 ms | transparency unsupported | not discussed | minor view-dependent shading differences |
| Zhejiang (Yang et al., ~2025) | shade one eye per frame (alternating) | warp + history alignment | n/a | accumulated history + low-pass | n/a | n/a | flicker from alternation, handled by pixel selection |
| Luke Ross AER (legacy) | **CPU and GPU: one eye per engine frame** | runtime rotational reprojection of the stale eye | none | none (stale image) | n/a | per mod | doubling of moving objects, strafing/driving doubling; "no doubling when you rotate your head" |
| Luke Ross AER v2 | as AER | optical-flow reconstruction of the stale eye | n/a | n/a | n/a | n/a | reduced ghosting, needs steady refresh-rate fps |
| UEVR AFR | CPU and GPU (one eye per tick) | eyes from different game times | none | none | TAA needs per-eye view state ("Ghosting Fix") | n/a | "eye desyncs and usually nausea" |
| **PureDark AFW (2026, betas)** | CPU and GPU, engine at full rate one eye per frame | **every frame**, depth + velocity | per-game scripts for first-person arms | combined stereo + previous frame ("Combined Warping") | volumetrics "issue between the eyes" | UI fix | white specks, hair edges, weapon double vision without scripts |
| **OFXR OSR (2026, GPL)** | as AFW (reconstructs the skipped eye) | **every frame**, same-instant stereo warp + same-eye motion-compensated history | camera-attached surfaces special-cased | mirrored background inpaint | glow/haze displaced by disparity | HUD can double in some games | listed per game |
| Halcyon AER / DIBR (our reference, GPL) | AER: one eye per frame; DIBR: one render copied/warped to both | AER: each eye tagged with its render pose | none | DIBR: tunable gains | n/a | drawn once | players report "auras" around characters |

Details and sources:

- **Meta Stereo Shading Reprojection** (Jian Zhang, Simon Green, 2017-08-03):
  https://developers.meta.com/horizon/blog/introducing-stereo-shading-reprojection-for-unity/ . Pipeline: render left,
  save colour+depth before transparency; **depth-only pass for the right eye**; per right-eye pixel, reconstruct world
  position from right depth, project into left, fetch colour if depths "approximately equal"; shade only the rejected
  pixels in the right eye. "A pure pixel shading GPU optimization": 21% whole-frame GPU on a GTX 970 test scene.
  **No CPU saving**: the right eye still issues its depth pass and its rejected-pixel shading draws. It is the wrong
  tool for a render-thread-bound game.
- **Hybrid Mono Rendering**: https://developers.meta.com/vr/blog/hybrid-mono-rendering-in-ue4-and-unity/ . Near in
  stereo, far (default ~10 m) once in mono; the mono frustum must be the **union of both eyes' frusta**; transparents
  and post run in stereo after composite; draw calls 10,846 -> 8,583 in the Unity test; "scenes that have lots of
  expensive close-up content can see a performance decrease". (Date of the post not checked.)
- **Didyk, Ritschel, Eisemann, Myszkowski, Seidel, "Adaptive Image-space Stereo View Synthesis", VMV 2010**:
  https://diglib.eg.org/items/dd64809c-97f8-464d-b52e-4741f98ae37a , poster
  https://resources.mpi-inf.mpg.de/AdaptiveStereoViewSynthesis/Poster.pdf . One eye + depth, other eye by adaptive-grid
  warping, previous frames used against disocclusions.
- **Schollmeyer, Schneegans, Beck, Steed, Froehlich, "Efficient Hybrid Image Warping for High Frame-Rate Stereoscopic
  Rendering", TVCG 23(4) 2017**: https://www.uni-weimar.de/de/medien/professuren/medieninformatik/vr/research/real-time-rendering/3d-image-warping-and-multi-frame-rate-rendering-techniques/efficient-hybrid-image-warping-for-stereoscopic-rendering
  (adaptive grid, low-pass hole filling, transparency via per-pixel linked lists).
- **YORO, "You Only Render Once" (Chen et al., MobiSys 2025)**: https://arxiv.org/html/2506.15183v1 . Renders the
  dominant eye only; reprojector (per-pixel matrix `(VP_left)^-1 * VP_right`, per-row compute pass to avoid write
  conflicts) and patcher (fills holes from the background side only, foreground skipped). Purely spatial: "no temporal
  reuse or motion vectors". Near limit `D = (I/2) cot(theta/2)` (0.129 m for 75 mm / 60 deg), suggests rendering nearer
  objects conventionally; artifacts mostly below 0.5 m; no transparency (insert before the transparent pass). The paper
  doesn't quantify CPU draw-call savings.
- **Yang, Zhuge, Ji, Zhu, Jin (Zhejiang), "Accelerating Stereo Rendering via Image Warping and Spatio-Temporal
  Supersampling"**: https://mob-fgsr.github.io/VRPage . Shades one eye per frame, **alternating**, reprojects the current
  frame to the other eye, fills holes from accumulated history then low-pass; a heuristic pixel selection exists "to
  avoid flickering caused by alternate viewpoint projections". 4K unshaded synthesis 1.52 ms on an RTX 4070 Ti. Venue
  not stated (archive named "VR25") **[unconfirmed venue]**.
- **Luke Ross R.E.A.L. VR, AER**: README of the GTA V mod, https://github.com/LukeRoss00/gta5-real-mod : "render just
  one eye per frame, and display the previous frame for the other eye"; "one of the two eyes will always have 11 ms of
  additional latency"; "No doubling will be seen when you rotate your head" (the runtime's timewarp/reprojection
  handles rotation); doubling appears when driving fast or strafing near walls; turn ASW / Motion Smoothing off. **AER
  v2** (March 2023) "reduces ghosting", and R.E.A.L. VR 19.0.0 added "a more accurate optical flow estimator for AER v2"
  (https://mixed-news.com/en/real-vr-mod-dlss-ray-reconstruction/ , 2025-04-15): so v2 reconstructs the stale eye by
  optical flow, i.e. temporal interpolation/extrapolation, not stereo depth warping. The Patreon post itself
  (https://www.patreon.com/realvr/posts/aer-v2-152398605 ) refused automated fetches; search-engine extracts of it say
  the old mode became "Legacy AER" and that "1/2 rate" and "1/3 rate" modes were added **[unconfirmed at the source]**.
  The VRto3D wiki: AER v2 "best experience ... requires the most GPU/CPU power", 1/2 rate "may cause blocky tearing on
  fast-moving objects" (https://oneup03.github.io/VRto3D/wiki/Luke-Ross-RealVR-Mods ).
- **UEVR rendering methods** (official docs, http://docs.uevr.io/print.html ): Native Stereo (engine stereo, best);
  Synchronized Sequential ("renders both eyes one after the other on the same engine tick", worse performance, TAA
  ghosting/doubling, motion blur must be off; sub-modes Skip Draw / Skip Tick); AFR ("game world advancing time in
  between frames. Causes eye desyncs and usually nausea"). UEVR's "Ghosting Fix" gives each eye its own UE view state so
  temporal vectors point at the same eye's previous frame (OFXR's V847 note, link below).
- **PureDark AFW**: release notes cited above. Concept per OFXR's integration notes: the provider takes "the source eye
  colour, the converted depth, the camera data of both eyes" plus composed motion vectors, and a "Framewarp mode" with
  "Other eye only (mode 1, no previous frame)" and "Combined" (other eye + previous frame)
  (https://github.com/tig3rmast3r/OFXR-Bridge/blob/v0.4.0/docs/OSR_FULL_WARP.md ).
- **OFXR OSR**: design note https://github.com/tig3rmast3r/OFXR-Bridge/blob/v0.4.0/docs/OSR_FULL_WARP.md (summarised in
  section 2; the most detailed public description of this exact technique I found), hole fill
  https://github.com/tig3rmast3r/OFXR-Bridge/blob/v0.4.0/docs/OSR_HOLE_FILL.md , history only for missing surfaces
  https://github.com/tig3rmast3r/OFXR-Bridge/blob/v0.4.0/docs/V890_OSR_VISIBLE_WARP.md , moving-object halos
  https://github.com/tig3rmast3r/OFXR-Bridge/blob/v0.4.0/docs/V767_OSR_MOVING_HALOS.md , scene cuts and peer pose
  https://github.com/tig3rmast3r/OFXR-Bridge/blob/v0.4.0/docs/V765_OSR_POSE_SCENE.md , UEVR AFR
  https://github.com/tig3rmast3r/OFXR-Bridge/blob/v0.4.0/docs/V847_UEVR_AFR_OSR.md .
- **Halcyon's own modes** (GPL, `reference/MassEffect2-VR`): AER tags each eye with "the pose it was rendered at
  (anti-ghost)" and submits it with that pose (`src/me2_xr.cpp` `g_aerHistPose`); DIBR copies one full-frame render to
  both eyes through a tunable depth warp (`src/d3d_capture.cpp`). Nexus users of the same mod: alternating-eye and
  reprojection modes "destroy performance and make characters have auras"
  (https://www.nexusmods.com/masseffectlegendaryedition/mods/3397?tab=posts , user posts, anecdotal).
- **NVIDIA Reflex 2 Frame Warp** (2025-01-06): https://www.nvidia.com/en-us/geforce/news/reflex-2-even-lower-latency-gameplay-with-frame-warp
  - late warp of the finished frame to a newer camera, "small holes ... where the change in camera position reveals new
  parts of the game scene", inpainted by a "predictive rendering algorithm that uses camera, color and depth data from
  prior frames". Same hole problem as ours, flat screen only, unshipped.

## 2. The moving-head problem

There are two different reconstructions, and they fail differently:

1. **Temporal** (the eye's own previous image moved to the current pose): AER, runtime reprojection, ASW, Motion
   Smoothing, AER v2. Errors grow with time and motion: head translation (rotation-only reprojection ignores it, see
   section 4), game-camera locomotion and turning the runtime never sees, and object motion. Luke Ross: one eye "always
   [has] 11 ms of additional latency"; strafing/driving doubles. UEVR: AFR "causes eye desyncs".
2. **Spatial, same instant** (the other eye of *this* frame, from this frame's colour and depth): Meta SSR, YORO, the
   warp half of AFW/OSR. The error does **not** depend on head or camera motion at all: both cameras belong to the same
   instant and differ only by the eye baseline (~64 mm). What remains is the same in a still and a moving frame:
   disocclusion bands beside near objects, view-dependent shading, transparency and glow at the wrong depth, and the
   strip of the destination frustum the source eye never saw (hence Hybrid Mono's union frustum, our guard band).

**The state of the art for doing it every frame** (PureDark AFW and OFXR OSR, 2026, both in daily use on SteamVR) is to
always run the spatial warp and use temporal data **only to fill what the warp cannot resolve**:

- Reconstruct the peer eye at the **source eye's instant** and submit both eyes as one coherent pair: OSR "returns the
  peer camera position used for rendering ... Only the reconstructed eye's XYZ changes. The real eye, peer orientation,
  FOV and display time are preserved" (V765); for UEVR AFR "the real eye is relocated in place to the same pose, so both
  eyes of the frame share one head pose: the pose of the frame's display slot" (V847).
- **History never overrides a valid current-warp pixel** (V890: "History ... cannot replace or deform pixels already
  visible in the current stereo warp"; it removed "character tremble"). History is the destination eye's own last real
  frame (at most four publications old), moved by camera reprojection through its depth plus per-pixel object motion
  from the game's motion vectors, accepted at 3% relative depth agreement, and only where the source eye could not have
  seen the surface (OSR_FULL_WARP step 2-3).
- **Camera translation vs rotation**: "Whether the other eye 'should have seen' a previous-frame surface is only a
  question when the camera has translated ... standing still, or only turning the head, [the previous frame] looked along
  the same ray" (OSR_FULL_WARP). So rotation is free; translation is where history needs depth tests.
- **The leading eye's band** while strafing is "background no input has seen" (the other eye and the previous frame are
  both behind the object); OSR fills it by mirroring the background across the band's background edge, falling back to
  an 8-direction farthest-surface search within 48 px; runs are bounded by the nearer (occluder) and farther
  (background) depth (OSR_FULL_WARP step 4, OSR_HOLE_FILL).
- **Silhouette halos**: anti-aliased edges carry the background's depth, so warped edge pixels land one disparity away
  as a dashed outline; OSR drops halo pixels by a parallax test (camera motion) and a "no nearer surface within two
  texels in this frame's warp" test (object motion) (OSR_FULL_WARP, V767).
- **Near, camera-attached geometry** (a flat game's weapon): warping it as world geometry failed ("a gun 30 cm away was
  thrown 160 to 230 texels while strafing and came out half missing"); OSR keeps texels nearer than 0.6 m attached to
  the camera and takes them from the eye's own previous frame. A crossbow at ~0.09 units had "about 1000 px of
  disparity", so a 1.6 mm separation error moved it 26 px (OSR_FULL_WARP). For VR motion controllers this attachment
  rule does **not** transfer (tracked hands move relative to the head), which is why our native near pass is the more
  correct choice; see recommendation 2 for making it cheap.
- **Scene cuts** drop history (a 32x18 colour/depth grid compare, camera jump with no overlap) (V765).
- **Per-eye temporal engine state**: UEVR AFW/OSR require "Ghosting Fix" (each eye its own UE view state) or "the
  reconstructed eye ghosts everywhere" (V847). The UE3 equivalent is one `FSceneViewState` per eye (Halcyon allocates
  view states; ME2VR used an "isolated `FSceneViewState`", research/13). With alternating eyes each eye's state advances
  every second frame: check eye adaptation, occlusion-query history and motion blur on the real eye.
- PureDark's notes on refresh: aim for the refresh rate with the engine; combine with Motion Smoothing/ASW/SSW only on
  120 Hz+ headsets "so that at least the engine fps can hit 60" (UEVR AFW beta.5/6 notes).

**Why our AFW gated on stillness, read against this**: research/78's physical report found the 126 rejections came from
the clipped-pair checks, and an offline camera comparator rejected a pair at **0.30 mm** of translation (tolerance 0.25
mm per axis), while 0.20 mm passed. A pairing check against a stored or predicted camera is the opposite of what
AFW/OSR do: they warp into whatever camera the peer eye is submitted with. Moving frames therefore never reached the
warp. (That conclusion is mine, drawn from our own report plus the OSR design; the report itself says the failing check
on the right-eye requests is not identified.)

## 3. CPU-bound specifically

What removes render-thread work (the engine's second scene traversal: visibility, occlusion, draw submission) versus
what only removes GPU shading:

| Approach | Removes 2nd traversal on CPU? | Notes |
|---|---|---|
| Meta Stereo Shading Reprojection | **No** (right-eye depth pass and re-shading draws remain) | GPU only |
| Hybrid Mono | Partly (far objects drawn once) | draw calls 10,846 -> 8,583 in Meta's test; ME2 interiors are mostly near |
| YORO / same-frame warp (our mode "AFW only") | **Yes, fully** | our measured AFW-only render thread 2.72-2.80 ms vs 6.98-7.51 ms stereo (repo, stereo-and-image.md) |
| AER / AFR / PureDark AFW / OSR | **Yes**: one eye per engine frame | engine runs at full rate; each real eye at half rate, peer synthesized |
| Our native near pass (second engine render clipped at 1.25 m) | No: it is a second traversal, cheaper | our sweep: AFW + near 6.71 ms, + distance cull 5.31 ms; kept 40-46% of the AFW-only saving (repo) |
| Instanced stereo / single-pass stereo / multiview | Halves draw submission, not visibility | UE: "a single instanced drawcall to render to both stereo views", https://dev.epicgames.com/documentation/unreal-engine/API/Runtime/RenderCore/FStereoShaderAspects/IsInstancedStereoEnabled ; Unity: "Single Pass Instanced heavily decreases CPU use", https://docs.unity3d.com/2019.3/Documentation/Manual/SinglePassInstancing.html ; NVIDIA SPS (Pascal, D3D11 via NVAPI, shaders recompiled), https://developer.nvidia.com/vrworks/graphics/singlepassstereo . Needs every vertex shader changed in an injected UE3 game. |
| Record and replay the first eye's D3D11 stream with the second view | Removes visibility and the engine pass, keeps driver submission | ours on LE1 (`plugin/DrawReplay`, sharePass 2/3/5; One-Draw saved 2.3 ms / 20% at LE1's heaviest cell); **not attached on ME2/ME3** (parity ledger row R03) |
| Shared visibility (our `heldVisibility`) | Removes part of visibility only | already on in ME2/ME3 |

How shipping alternate-eye mods make half-rate eyes tolerable:

- Legacy AER leans on the **runtime's per-eye reprojection** for head rotation and accepts doubling of moving objects
  (GTA README); its author says ghosting is barely noticeable at ~90 fps and worse at lower rates (search extracts of
  his Patreon, **[unconfirmed at source]**).
- AER v2 adds optical-flow reconstruction of the stale eye (mixed-news); PureDark AFW and OFXR OSR replace the stale
  eye with a **same-instant depth warp** plus history, so neither eye is ever temporally stale.
- All three say to turn the runtime's own interpolation off (GTA README; PureDark notes "Don't use Motion
  Smoothing/ASW/SSW ... Those will limit the game fps to half"; OFXR README "Turn off your VR software's own frame
  interpolation, such as SteamVR Motion Smoothing").

## 4. SteamVR and PS VR2 specifics

- **Per-eye poses are part of the API.** OpenVR submits each eye separately with an optional per-eye pose:
  `VRTextureWithPose_t::mDeviceToAbsoluteTracking` "Actual pose used to render scene textures", flag
  `Submit_TextureWithPose` (openvr.h, SDK 2.18.4, https://github.com/ValveSoftware/openvr/blob/master/headers/openvr.h ).
  OpenXR has one `displayTime` per `xrEndFrame` but a pose per projection view; "the pose of each
  XrCompositionLayerProjectionView is evaluated over time by the compositor" and "a runtime may reproject the layer over
  time" (https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrCompositionLayerProjection.html ); apps "may submit an
  XrCompositionLayerProjectionView which has a different view or FOV" than `xrLocateViews` returned, and "the runtime will
  map the view and FOV to the system display appropriately"
  (https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrCompositionLayerProjectionView.html ).
- **Does SteamVR reproject each eye from its own pose?** Valve does not document it explicitly **[unconfirmed by
  Valve]**, but AER (one eye submitted with an older pose every frame) works on SteamVR with "no doubling ... when you
  rotate your head" (GTA README), Halcyon's ME2 AER submits each eye with its own render pose, and OFXR snaps its slot
  pose to SteamVR's native slots so "SteamVR reprojects it from that pose" (V847). Moderate-high confidence: yes, per
  view.
- **Rotation-only.** Valve's GDC 2016 talk: "Rotation reprojection is eye-centered, not head-centered, so reprojecting
  from wrong location"; "ICD (inter-camera distance) artificially narrows during reprojection"; positional reprojection
  "still an unsolved problem" (Vlachos,
  https://www.slideshare.net/slideshow/alexvlachosadvancedvrrenderingperformancegdc2016/59820360 ). The current OpenVR
  header has `depthReprojection*` settings keys, so SteamVR may now use submitted depth, but there is no public
  description **[unconfirmed]**. Consequence: a stale eye reprojected by SteamVR is corrected for head rotation only;
  head translation, in-game locomotion and the game's smooth turn are not corrected (the runtime never sees game camera
  motion). An app can fold the game camera's delta since that eye's render into the pose it submits for the stale eye
  (my inference, not found in a source).
- **Motion Smoothing**: extrapolates from the last two delivered frames using GPU video-encoder motion vectors, engages
  only on dropped frames and then halves the app to 45 (or 1/3) (Vlachos via Road to VR, 2018-10-18,
  https://roadtovr.com/steamvr-motion-smoothing-asw-alex-vlachos/ ). With alternating stale eyes it would see the eye
  alternation as motion; every alternate-eye project above says turn it off. OpenVR's `Submit_FrameDiscontinuity`
  "will prevent motion smoothing from attempting to extrapolate using the pair" (openvr.h) for cuts. Per-app fixed
  throttling (1/2, 1/3 of refresh) exists in SteamVR and an app can request half rate via `preferHalfFramerate` in
  `vrpreferences.json` for Steam titles (https://partner.steamgames.com/doc/steamhardware/steamframe/vrpreferences );
  not available to a mod by that route.
- **PS VR2 on PC**: the PlayStation VR2 app contains the SteamVR driver; SteamVR offers **90 Hz or 120 Hz**; eye
  tracking/foveation, HDR and the other headset features are not available on PC (UploadVR review, 2024-08-07,
  https://uploadvr.com/playstation-vr2-pc-adapter-review ); AMD users got the 90/120 choice and the head-turn warping
  bug was fixed in app 2.0.0 (2024-09-13, https://www.uploadvr.com/sony-fixes-playstation-vr2-on-pc-distortion-issue/ ).
  Sony's PC settings page lists "Render Resolution, Motion Smoothing" in SteamVR
  (https://www.playstation.com/en-sg/support/hardware/pc-ps-vr2-settings/ ) and its troubleshooting page suggests
  turning Motion Smoothing off (https://www.playstation.com/en-ca/support/hardware/pc-ps-vr2-troubleshoot/ ). On PC,
  reprojection is SteamVR's; I found no PS VR2-specific PC reprojection **[unconfirmed]**. (On PS5, Sony's own 60 -> 120 Hz
  reprojection mode produces a well-known double image, https://uploadvr.com/psvr2-technical-analysis/ ; it is a console
  feature.)
- **Budgets**: 90 Hz = 11.1 ms, 120 Hz = 8.3 ms. With one eye at ~5 ms of render thread, full-rate one-eye rendering
  fits 90 Hz with margin; at 120 Hz the one eye plus the current native near pass (~+2.6 ms in our sweep) is tight.
  Rough disparity at PS VR2 density (assume ~20 px/deg; my estimate): about 73/z px for depth z in metres, so ~59 px
  at 1.25 m, ~7 px at 10 m, 1 px only beyond ~70 m. Disocclusion bands beyond the 1.25 m near cut are therefore at
  most a few tens of pixels, the same order as OFXR's 20-25 px bands and 48 px fill reach.

## 5. Recommendations (ranked)

1. **Run the same-instant warp every frame; gate history, not the warp (the AFW/OSR rule).**
   Latch one head pose per present for both the full eye and the clipped near pass; warp into exactly the camera the
   clipped pass rendered with (or derive it from the full eye's camera plus the eye offset and render the near pass with
   it); submit that camera's pose for the synthesized eye. Drop the stationary-camera policy and the sub-millimetre
   camera comparator; reject only on real discontinuities (cut, teleport, projection/size change). Use the destination
   eye's own previous real frame only for pixels the warp cannot resolve, with depth agreement and camera+object motion
   compensation (V890), then background-mirror inpaint; and never answer a failure by copying one eye into both (that is
   the flat flash): present the warp without history, or the last good pair. Why first: it is the only change that
   turns the measured saving (render thread 6.48 vs 12.01 ms median in the Freedom's Progress sweep; 5.31 vs ~7.2 ms in
   the control pairs) on while moving, and the two mods doing it on SteamVR today run it at full refresh. Risks:
   disocclusion bands and halos while strafing, glow/translucency warped at background depth, alternation shimmer, UE3
   per-eye view-state effects; needs a still-and-moving A/B against two rendered eyes (mode 2) before it ships.

2. **Make the second eye's near content cheap: replay only the player's own draws instead of a second engine render.**
   The native near pass costs about 2.6 ms of render thread even with the distance cull (6.71 / 5.31 ms vs AFW-only
   2.72-2.80 ms). Record the full eye's draws for Shepard's body, hands and weapon (and other primitives under 1.25 m)
   and replay just those with the second eye's view, depth-tested against the warped depth, using the LE1 replay's
   machinery (`plugin/DrawReplay`, the `T(pvt2 - pvt1) x TVP2` substitution, since the eye sits in each draw's
   LocalToWorld). Why: it keeps the correct (tracked, non-camera-attached) hands and gun that OSR's camera-attached
   shortcut cannot provide in VR, at a few dozen draws. Risks: identifying the draws, per-draw lighting passes, post
   effects (bloom/DoF) not applied to replayed draws, and ME2's replay seams are not attached yet (ledger R03).

3. **Port One-Draw replay to ME2 as the artifact-free fallback.** It removes the second UE3 traversal with exact stereo
   (LE1: 2.3 ms / 20% at the heaviest cell) and needs no synthesis or history; research/78 already names D3D11 instanced
   stereo on the heaviest opaque pass as the next step past it. Why: real CPU saving with no image risk, usable while
   AFW's quality is unproven. Risks: replay costs driver submission, so it saves less than AFW; ME2/ME3 seams missing.

4. **Plain AER with per-eye poses (Halcyon's ME2 mode 2 or ours) as the cheapest baseline**, with the game camera's
   delta since each eye's render folded into its submitted pose so SteamVR's rotational reprojection also covers the
   game's smooth turn. Why: halves CPU per frame with no synthesis cost. Risks: doubling of moving objects and of
   locomotion/strafing (SteamVR corrects rotation only), half-rate eyes, and the ghosting complaints that drove Luke Ross
   to AER v2 and PureDark to AFW. Useful as a comparison point, not as the target.

Avoid for this problem: Stereo Shading Reprojection (GPU only), Motion Smoothing/throttling (halves engine rate and
input freshness, and the owner's rule rules out asking players to change SteamVR settings), DLSS frame generation (no VR
output).

**The single most important fact:** a synthesized eye made from the *same instant's* source eye is exact under any head
or camera motion, because both eyes then differ only by the fixed eye baseline. Motion matters only to the history used
to fill disocclusions. So the warp must target the exact pose submitted for that eye and run every frame; only the
history may be gated (PureDark AFW and OFXR OSR do exactly this, every frame, at full refresh on SteamVR).

---

## Not confirmed / open

- Luke Ross's own AER v2 description (Patreon refuses automated fetches); the "1/2 rate / 1/3 rate / Legacy AER" names
  come from search extracts and the VRto3D wiki.
- Whether SteamVR's compositor uses submitted depth for positional reprojection (keys exist in openvr.h 2.18.4).
- Valve's explicit statement that each eye is reprojected from its own submitted pose (inferred from API and practice).
- Venue/year of the Zhejiang paper; date of Meta's Hybrid Mono post.
- Whether the owner's "version 4 beta" is PureDark's AFW v1.0-beta.4 or OFXR-BRIDGE 0.4.0 beta (ask the owner where
  they saw it).
