---
type: Gotcha
title: On an HDR display ME2's swap chain is R16G16B16A16_FLOAT in gameplay, and Halcyon's ME2 renderer copies it into 8-bit eyes with a CopyResource D3D11 drops
description: With Windows HDR on, ME2 renders gameplay into a float swap chain whatever DesiredRange says; Halcyon's ME2 renderer assumes an 8-bit one, so its eye copies do nothing (stale or black eyes), its SFR left eye is never captured and its UI treatment never runs. EyeCopy draws the float frame into the eyes; [Colour] hdrDisplay = -1 keeps the game at 8 bits.
tags: [le2, le3, halcyon, renderer, hdr, d3d11, test-loop]
status: stable
timestamp: 2026-11-14T21:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-14T21:00:00Z }
bitten: [2026-11-14, 2026-11-29]
---

# Symptom

| wording | where |
|---|---|
| "in gameplay the eye images are the main menu's backdrop" (it was ME2's loading screen, the mass relay wireframe) | first lane B agent's snapshots after the main menu's Resume, 2026-11-14 |
| "the eye snapshot is black in both eyes" after `tools/le2-halcyon-run/load.ps1` | lane A's and lane B's runs, 2026-11-14 |
| the desktop mirror shows gameplay; `[SFR] Draw replay #3000 ok=1`; the snapshot JSON lists no layer errors | `Logs\LE2MEVR.log`, `MELE2VR_Log.txt`, `snapshots\<stamp>.json` |
| `[SFRDIAG] ... totalCaps=0`, `[UIGATE] ... ui=0 ... fmt=10` in gameplay | `MELE2VR_Log.txt` with `Diagnostics=1` |
| "flat display, no life-size" in the headset (Quest 3 over Virtual Desktop, Windows HDR on, `hdrDisplay = -1`) | the owner, 2026-11-29 |
| `source-left.png` and `source-right.png` pixel-identical outside menus while the JSON says stereo mode 2 | `snapshots\<stamp>-source-*.png`, 2026-11-29 |
| every `[MEVR-STEREO] submit` line "0.0000 m apart"; `[STEREODEAD] ... NO-OP` every second or two; render 1 without "(left eye's snapshot N)" in the depth layer's clear lines | `MELE2VR_Log.txt`, `Logs\LE2MEVR.log`, 2026-11-29 |
| `the game's swap chain is 4352x2448 format 10` after three `answered SDR` lines | `Logs\LE2MEVR.log`, 2026-11-29 |
| "almost a type of double vision when it comes to things like the heads-up display. It's now putting the click to interact on both the left and right display options. And more importantly, their position is almost mirrored instead of trying to do a depth effect for the menus." | the owner in ME2, build 0.5.0+6cbc82a709 (the float-frame stereo fix in), 2026-11-29 |
| `overlays: game UI goes to the body-locked HUD panel` and then no `[MEVR-HUD] UI draw to the HUD panel` or `[MEVR-HUD] panel layer:` line in the whole session; `session-judge.py`: `[bad] float-ui-in-eyes` | `Logs\LE2MEVR.log`, 2026-11-29 17:17 |
| ME3: `[PRESENTATION] submit=CAPTURE_STALL_MONO` through gameplay, both eyes the 1024x1024 mono quad, `[SFRORDER] ... C C C C C C D`, `the game resized its swap chain: asked 3072x2216 format 10` | `ME3PassiveDxgiProbe.log`, `Logs\LE3MEVR.log`, lane STEREO2 on the fake headset with `hdrDisplay = 0`, 2026-11-29 |

# Cause

D3D11's `CopyResource` copies only within one typeless format family and drops anything else without an error (only the
debug layer would say so). Halcyon's ME2 renderer fills its eye images and its flat panel with `CopyResource` from the swap
chain's buffer 0, and assumes that buffer is R8G8B8A8_UNORM. On a display with Windows HDR on, ME2 makes it
R16G16B16A16_FLOAT (format 10) in gameplay even with `[HDR] DesiredRange = DynamicRange_SDR` (the title is still format 28;
LE1 keeps format 28 on the same machine). The eye images (format 29 swapchains, backed as 27) then keep whatever reached
them while the frame was 8-bit. The same assumption breaks the SFR left-eye capture (no backbuffer draw between the two
passes in the float frame) and the UI classifier (`IsUiDrawNow` wants format 28).

2026-11-29 (the owner's flat ME2, build 0.5.0+bcec1d5e on a Quest 3 over Virtual Desktop): the game made format 10 from its
first frame although the hook answered SDR three times. No commit between the last good build (1a718bf2) and bcec1d5e touches
the HDR path. The fake headset with the same build and settings, `DesiredRange` Auto, Virtual Desktop's FOVs, tracked hands
and the late frame wait stays at format 28. The leading suspect: Virtual Desktop's and Meta's virtual monitors (each a
display adapter of its own) give the game an output the hook didn't cover. Only the first adapter's first output was
patched, and only three answers were logged. In the float frame ME2 composites each pass into a float target of its own and
draws the backbuffer once a present, after pass 1. Every scene clear then sits at bbDraws 0 (`[CLEARMAP] ... bbDraws=1 ...
map= x@0 x@0 ...`), and pass 0 is never captured. Taking pass 0 from that target gives a stereo pair, but its tone is
before the game's final draw: the left eye comes out washed out (commit e8cf31e3, reverted). Research/le2-hdr.md section 9
has the details.

# Check

`tools/snapshot.ps1` in ME2 gameplay: `<stamp>-source-left.png` shows the game, `-copied-left.png` and `-left.png` don't.
The host log says `halcyon le2 bridge: eye copy from 4096x2304 format 10 ... into ... format 27` and `the game's swap chain
is 4096x2304 format 10`. Windows' HDR state: DisplayConfig's advanced colour info (the research note has the query).
`python tools/session-judge.py --mod <Win64>\Logs\LE2MEVR.log`: `float-swap-chain` (that line) and `stereo-flat` (the host's
once-a-minute "[MEVR-STEREO] flat stereo: N of M life-size frames ... both eyes at one place", on all three games) both say
bad. The `hdr display:` lines name every adapter and output, each distinct answer, every resize's format and the swap
chain's colour-space questions. To reproduce it on the fake headset: `[Colour] hdrDisplay = 0` and `[HDR] DesiredRange =
DynamicRange_Auto` in GamerSettings.ini. ME3: `prep.ps1 -Game LE3 -RendererPreview -PreviewHdrDisplay 0` (ME3 decides at
startup, so the key must be there before the launch) and `load.ps1 -Fixture citadel-gameplay`.

# Fix in place

- `plugin/EyeCopy` (`MevrBridge::CopyIntoImage` in `CopyTextureToEyeFullFrame` and the flat panel's copy): a source of
  another format family is drawn through an sRGB view of the image instead of copied. The eyes show the game; both eyes
  are still one picture in a float frame.
- `[Colour] hdrDisplay = -1` in `ASI\LE2MEVR.ini`: the game's `IDXGIOutput6::GetDesc1` is answered SDR, ME2 stays 8-bit,
  and Halcyon's stereo pair and UI treatment work. LE2's default, an interim stop gap (the owner, 2026-11-14) until
  native HDR works (research/le2-hdr.md); then back to 0, the display's answer.
- Never change Windows' HDR setting to get around it (the owner, 2026-11-29: players have Windows HDR on; the fix must work
  with it).
- Since 2026-11-29 (`plugin/HdrDisplayPolicy`): GetDesc1 is hooked on every adapter's every output, at every factory the game
  makes; the captured swap chain's `CheckColorSpaceSupport` answers HDR10 and scRGB as not presentable with `hdrDisplay = -1`;
  its resizes and colour-space settings are logged. Whether that keeps ME2 at 8 bits while Virtual Desktop streams is
  unverified: the owner's next session says.
- Since 2026-11-29 ME2's SFR works in the float frame (`[MEVR]` in le2 d3d_capture.cpp: `MevrLearnFrameTarget`,
  `SfrCountBackbufferDraw`, `MevrFloatFinalDraw`, `MevrFinishFloatPass0`). The game's own float target is learnt as the
  backbuffer draw's source and its draws mark the passes. Pass 0's image is copied from it as pass 1 opens, and the game's
  final draw is run once more on it into the left eye, so both eyes get the game's own tonemap. On the fake headset with
  `hdrDisplay = 0` (title format 28, format 10 after the load's resize) the eyes differ by 35% of pixels with medians 70/70
  and p90 227/227, 0.063 m apart. `hdrDisplay = -1` is unchanged (format 28, 33%, 46/46). The UI in a float frame still went
  into the eyes, not to the HUD panel (`IsUiDrawNow` wants format 28): each eye its own pass's HUD at one screen place, the
  owner's "double vision" (2026-11-29 evening).
- Since 2026-11-29 (lane HUD1, research/le2-hdr.md section 10) the float frame's UI reaches the HUD panel: `IsUiDrawNow` in
  le2 and le3 d3d_capture.cpp accepts the game's own float frame target by pointer, the panel's "after the left eye" counts
  from pass 0's raw copy, a float UI target gets an 8-bit panel, and the panel's blit undoes the HDR UI shaders' dimming
  (0.757 on this machine). Fake headset, `hdrDisplay = 0`, Save 4: no HUD in either eye source, the HUD layer at the 8-bit
  coverage, the eyes still 40% apart. The census line `[MEVR-UI] float frame: the game's UI drew into its own frame target N
  times before pass 0's copy ... and N after it` says where the draws went; `session-judge.py`'s `float-ui-in-eyes` says when
  none reached the panel.
- ME3 has it too, and the same fix since 2026-11-29 (lane STEREO2; `[MEVR]` in le3 d3d_capture.cpp: `MevrLearnFrameTarget`,
  the frame target's draws arming `SfrNoteBackbufferDraw`, the raw copy at the arming clear in `SfrMaybeCapturePass0AtClear`,
  `MevrFloatFinalDraw` and `MevrFinishFloatPass0`). With `hdrDisplay = 0` ME3 resizes its swap chain to format 10 at startup
  (`CheckColorSpaceSupport(1)` answered 0x3, `SetColorSpace1(1)`). Before: `[SFRORDER] C C C C C C D` (one backbuffer draw,
  after both passes), `[PRESENTATION] submit=CAPTURE_STALL_MONO` for the whole of gameplay, both eyes the 1024x1024 mono quad,
  submitted "0.0000 m apart" (mode 0). After: `C C C F C C C F D` (F: a draw into the game's own target), the capture at clear 4
  every present with no misses, the eyes 46% apart with medians 85/85 and p90 245/245, 0.063 m apart, CAPTURE_STALL_MONO only
  for 80 ms at the load. `hdrDisplay = -1`: format 28, 33-34%, 50/50, p90 139/138, unchanged. ME3 says it as its presentation,
  not as STEREODEAD: `session-judge.py`'s stereo-dead-sustained counts `CAPTURE_STALL_MONO` now, and `float-swap-chain-resize`
  (warn) names the resize.

# Citations

- [research/le2-renderer-integration.md](../../../research/le2-renderer-integration.md), "The black eyes": the runs, the
  formats, the fixes.
- `src/plugin/EyeCopy.cpp`, `src/plugin/HalcyonLe2Bridge.cpp` (`OnFactory`, `CopyIntoImage`, `OnEyeCopied`),
  `src/halcyon/le2/me2_xr.cpp` (`CopyTextureToEyeFullFrame`), `src/core/d3d11/Blit.cpp`.
- LE1's float frame: [research/27-colour.md](../../../research/27-colour.md) section 7c.
