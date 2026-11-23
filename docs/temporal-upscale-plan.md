<!-- SPDX-License-Identifier: MIT -->
# Temporal upscaling (the FSR 3 family) on the three games, and a faster way to verify it

2026-11-23, the owner: "plan on how we could implement FSR3 and faster mechanisms for verification". The research behind it:
[research/83](../research/83-fsr3-temporal-upscale.md) (the SDK, the D3D11 routes, the inputs, the design, section 9 FSR 4),
[research/87](../research/87-headset-shimmer.md) (the shimmer measure and what FSR 1 can't fix), [research/82](../research/82-dlss-nr-native.md)
section 7 (the shared groundwork and the D3D12 bridge). The trilogy plan's entry is T60.

## 1. The goal and what "done" means

A temporal upscale and anti-aliasing stage on every game's eye images, `[Upscale] method = temporal`, **off by default** until
the owner has judged it; FSR 1 stays the default. It is worth shipping only if all of these hold, measured at the same pose
with section 3's tools (the numbers are research/87's Presidium set, the eyes on one 1912-wide grid):

| Gate | Pass |
|---|---|
| Shimmer, world paused, head turning | at a render scale of 0.67: at or below the full-size picture's (mean 2.37, 2.4% of pixels over 8 levels) |
| Stable detail (research/87's averaged-frame gradient) | at or above FSR 1 at 0.85 with sharpening 0.5 |
| Trails on the hands and gun (section 3.5) | under a threshold set from the full-size picture's own frame-to-frame change, with the reactive mask |
| The two eyes | the right eye's shimmer and trails within 10% of the left's (ME1's right eye is a replay) |
| Cost on the 4090 | GPU at most +1.5 ms a frame against FSR 1 at the same render size; render thread at most +0.2 ms |
| Resets | each reason (load, cut, recentre, dip, mode change, size change) logged and the first frame after it equal to the spatial picture |
| The owner's eye | ghosting, binocular shimmer, with Virtual Desktop's Space Warp on |

**Who gains:** players whose GPU is the limit (a lower render scale that still looks right) and everyone's picture (the
anti-aliasing FSR 1 can't give). The owner's 4090 is limited by the render thread: picture only (research/83 section 4).

## 2. The route

One stage with a **provider interface**, so the FSR version behind it can change without touching the rest:

```
struct TemporalInputs  { colour, depth (R32F, plain forward infinite Z), motion (RG16F, pixels), reactive (R8),
                         jitter px, render size, display rect, near/far, vertical FOV, frame ms, reset }
class  TemporalProvider { Create(eye sizes, flags) -> bool; Dispatch(eye, inputs, output UAV) -> bool;
                          Destroy(); Name(); GpuMemoryBytes(); }
```

1. **First provider: FSR 2.2.1 with AMD's own D3D11 backend** (research/83 route A: MIT, the game's immediate context, no
   second device). The quickest way to a picture, and it proves every input. It can never become FSR 3.1 or 4.
2. **Second provider, only if the gates say temporal AA is worth having:** FSR 3.1.6 through AMD's FSR API on a private D3D12
   device (route C, the bridge of research/82 section 7.4). It brings FSR 4 to AMD RX 6000-9000 owners with no extra code
   (research/83 section 9). It needs the owner's licence decision first: AMD's signed DLLs beside a GPL-3.0 program.
   Route B (a community D3D11 port of 3.1) only once its licence is known.

## 3. Faster verification (built first)

### 3.1 What it costs today (measured 2026-11-23)

| Step | Today | Where the time goes |
|---|---|---|
| One held-pose snapshot | about 8 s | request poll 1 s, replay switch 1.5 s, six PNGs at 2824x2880 encoded on the worker 3 s (`workerMs` 3047), depth PNGs while `submitDepth = 1`, two PowerShell starts |
| One configuration (27 poses) | about 4 min | the above, 27 times |
| A render-size change | about 4 min | a relaunch (the eye-size trick: SteamVR restarts, research/87 section 6) |
| A host code change (the stage lives in the host) | about 5 min | build, deploy, relaunch |
| The analysis | 4-20 min | single-threaded Python, golden searches per pair |

Research/87's sweep: about 70 minutes for 14 configurations at one spot.

### 3.2 V1: burst capture in the host

A request `burst.request` (`tools/burst.ps1 -Frames 60 [-Crop 0.5] [-Eyes left|both] [-Tag x]`): the next N presented frames,
each eye's **world layer only**, cropped on the GPU, copied to a ring of staging textures (mapped 2+ frames later, as
snapshots are), written by the worker as **raw 8-bit planes plus one JSON** (per frame: its index, the head pose, the eye
poses, the stage's jitter index and offset, whether the pair was held, reset reasons). No composites, no PNG encoding.
- Where: `plugin/TestLoop` beside the snapshot job (its staging and worker code), `core/vr/TestRequest` for the request's parse.
- **Consecutive frames are what temporal AA must be judged on**: it needs its history, so held poses (today's method) don't
  test it.
- Target: 60 frames in under a second of game time; written in a few seconds in the background.

### 3.3 V2: one motion per configuration

One synthetic recording per motion instead of nine files switched by PowerShell. Extend `tools/make-look-recording.py`:
- `--rate DEG_PER_S`: a slow continuous yaw (0.3-1 degree a second: 0.1-0.3 px a frame at 90 Hz);
- `--wobble MM`: a small head sway in translation.

The world paused (`tools/console.ps1 pause`), the recording looping, one burst per configuration: **about 15 s a configuration**
instead of 4 minutes.

### 3.4 V3: render scale without a relaunch [verify first: half a day]

BIOEngine.ini's `[SystemSettings]` has `ScreenPercentage=100` and `UpscaleScreenPercentage=True`. If UE3's `scale set
ScreenPercentage 67` renders the scene into a smaller rectangle live, under Halcyon's stereo and the one-Draw replay, then:
- the stage's input size changes live (the A/B of 0.67 against 0.85 in one launch);
- later, dynamic resolution for players.

The check: a snapshot at 100, 85 and 67 in one launch, the scene rectangle measured; the replayed right eye must follow;
`UpscaleScreenPercentage False` so the engine leaves the rectangle for us to scale. If it doesn't work, keep the eye-size trick
(`fake-headset-session.ps1 -AppResolutionScale`) and batch the sizes into few sessions.

### 3.5 V4: the measures as a tool in the repository

`tools/shimmer.py` (from research/87's scratch version), vectorised and run on all cores, unit-tested on synthetic pictures
(ctest `mevr-shimmer`: a smooth picture moved 0.4 px leaves under 0.2, an aliased one over 10). It reads bursts as well as
snapshot manifests and reports:
- **shimmer**: the residual after the best sub-pixel shift between consecutive frames (the head's known motion seeds the
  search: no wrong peaks);
- **stable detail**: the gradient of the frames registered and averaged;
- **trails**: the same residual inside the near mask (depth closer than 1.2 m: the hands and gun), from a replay that swings
  the right hand with the gun drawn (`make-walk-recording.py --grip --hands view` plus a `--swing` option);
- **the eyes**: every measure per eye, and the ratio right over left.

The result is a table and a pass/fail per gate (section 1).

### 3.6 V5: one command per A/B

`tools/upscale-ab.ps1 -Configs "fsr1:0.9,fsr1:0.5,temporal,temporal:nomask" [-Spots presidium,normandy] [-Motions turn,swing]`:
1. Inside `fake-headset-session.ps1`: go to each spot (research/87's Presidium route, the docked Normandy as the dark scene).
2. Pause the world.
3. For each configuration, set its keys live (through `ASI\LE1MEVR.ini`, which the host takes within 2 s), play each motion and
   take one burst.
4. Analyse, print the table, judge the gates.

Target: six configurations at two spots in **under 10 minutes including the launch**.

### 3.7 V6: the stage tested without the game

`mevr-upscale-preview --temporal` (the existing preview, WARP or the real GPU):
- a synthetic scene rendered per frame with the real jitter: thin lines at known depths, an alpha-tested leaf pattern, a
  checkerboard floor, and a near "gun" quad that moves against the camera;
- the camera turning and swaying;
- each frame fed through the real `plugin/TemporalUpscale` with our own vector and depth pass;
- the same measures as V4.

ctest `mevr-temporal-upscale-warp` holds the regressions: converges sharper than EASU when still; no trail on static edges
when turning; the D3D11 state the same before and after a dispatch. Seconds per code change, no game.

### 3.8 V7: smaller things that help every run

- `tools/snapshot.ps1 -WorldOnly`: skip the composites and quad layers.
- Snapshots skip the depth images unless `-Depth` is given.
- The host polls request files every 250 ms instead of once a second.
- **Smaller samples:** five poses in two directions answered research/87 as well as nine in three (the two eyes measured alike).
- **A hot-reloadable stage DLL** (the host loading `MEVR-upscale.dll` as it loads the mod): only if V6 doesn't make host
  relaunches rare. Its GPU resources must be released on the render thread at unload: the complexity is real.

## 4. The work, in order

Estimates are lane-days. At most two lanes at once (CLAUDE.md); one game run at a time (`run-lock.ps1`).

| # | Step | Days | Gate to pass before the next |
|---|---|---|---|
| P0 | The owner's yes to the downloads (section 6) and the shader compiler choice | — | — |
| P1 | V1 burst, V2 motions, V4 the tool, V5 the one command, V7 | 2 | today's research/87 FSR 1 table (sharpening 0.9 against 0.5) reproduced in under 10 minutes |
| P1b | V3 live render scale spike | 0.5 | works, or the fallback chosen |
| P2 | The jitter seam (research/83 5.2): `core/vr/TemporalUpscale`, `MevrBridge::EyeJitter` in LE1's `WriteMetricFrustumRawSEH` and the pass-1 record, `MevrSeams::EyeJitter` in `MevrMetricView.h WriteEyeFrustum` | 1 | `[Upscale] jitterOnly = 1`: a burst on a paused world shows each frame shifted by its Halton offset within 0.05 px, in both eyes, the right sign |
| P3 | Camera motion vectors and the FSR depth (research/83 5.3, `core/vr/CameraMotion`, shared with research/82) | 1.5 | **checked without FSR:** on a paused world under a continuous turn, frame t-1 warped by our vectors predicts frame t at the shimmer floor away from the near mask; inside it, the residual shows what camera-only vectors miss |
| P4 | History epochs (research/83 5.4) | 0.5 | each reset reason fires in its test, logged |
| P5 | V6 the offline harness | 1-1.5 | (in parallel with P6) |
| P6 | The FSR 2.2.1 D3D11 provider on ME1, the reactive mask, the settings keys, logs, the snapshot block (research/83 5.5-5.6) | 3-4 | section 1's gates on the fake headset |
| P7 | The owner in the headset (notes/headset-checklist.md) | — | the owner's judgment |
| P8 | **Decision:** keep as an option / move to FSR 3.1 through the bridge (2-3 days more, the licence first) / stop | — | — |
| P9 | ME2, then ME3 once its HUD panel is on (research/83 5.7) | 1-1.5 each | the same gates per game |
| P10 | Object motion for the hands and gun, only if the trails fail (research/83 5.9) | 2-5 | trails gate |

About **10-13 lane-days** to P9 with route A. About 3 of them (P1, P1b) is verification tooling that every other render A/B
(performance levers, VFX, hair, colour) will use too. P2-P4 is the groundwork DLSS-NR would also need.

## 5. Risks, and which check catches each

| Risk | Caught by |
|---|---|
| Ghosting on the hands, gun, characters (camera-only vectors) | V4's trails measure in every A/B; P3's warp check shows the vectors' blind spots before FSR exists |
| A frame rendered with one jitter and dispatched with another | P2's `jitterOnly` burst; the burst's per-frame jitter index against the stage's log; a mismatch resets, never guesses |
| ME1's replayed right eye (substituted matrices) | every measure per eye; the right-over-left ratio is a gate |
| State leaks on the game's immediate context | V6's state check; a burst with the stage on and then off must match today's picture |
| Post-tonemap 8-bit input (weaker highlight handling) | V4's measures on the bright Presidium; the owner |
| VRAM on 8 GB cards | the provider's `GpuMemoryBytes` logged at creation; the fake headset's 24 GB says nothing about 8 GB |
| Runtime reprojection (ASW, VD Space Warp) on a temporally filtered picture | only the headset (P7) |

## 6. Downloads (each needs the owner's yes before P6)

| What | From | Licence | Size |
|---|---|---|---|
| FidelityFX-FSR2 source at tag v2.2.1 | github.com/GPUOpen-Effects/FidelityFX-FSR2 | MIT | [verify] (the API source alone is small) |
| `0001-fsr-2.2-dx11-backend.patch` | github.com/GPUOpen-Effects/FidelityFX-FSR2-Unity-URP, `src/patch/` | MIT (the repository's) | over 10 MB |
| Only if the build needs it: `FidelityFX_SC.exe` | the FSR2 repository's tools | [verify]; a closed tool run at build time, else FXC from the Windows SDK | — |

P1-P5 need nothing downloaded.

## 7. What the owner decides

1. Start with P1 (the verification tooling) now? It pays for itself on every later render A/B.
2. The downloads in section 6, when P6 comes.
3. At P8: whether AMD's signed DLLs may ship beside the GPL-3.0 mod (route C, and FSR 4 with it).
