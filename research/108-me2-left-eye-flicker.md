<!-- SPDX-License-Identifier: MIT -->
# 108. ME2: the left eye flickers sideways in menus, the start screen and the dialogue wheel

Status: open (2026-12-02). Not reproduced on the fake headset; a counter for the owner's headset is in.

## The reports

- 2026-11-30 (research/102, the headset checklist): "ME2's title sequence flickers in the left eye only"; not looked at.
- 2026-12-02 22:17, the owner's bug report `2026-12-02-221705-LE2` (Biop_Procer, Lazarus): "When doing the dialogue
  wheel, my left eye kind of shimmers between left and right, when my right eye is very stable", also "the intro scene".
  The owner later: it is visible on the start screen before any level, it does not happen in regular gameplay, only in
  "the menus-based systems"; it needs watching over time (no single frame shows it).

## What was found

1. **Halcyon ME2's `[STALEEYE]` fallback** (`src/halcyon/le2/me2_xr.cpp`, the SFR submit): the left eye is the pass-0
   capture only when it was captured this frame (`GetSfrPass0CaptureSeq` advanced); otherwise the left eye gets the
   backbuffer, i.e. the right eye's image, and in life-size mode 2 both eyes declare pass 1's frustum. A frame without a
   fresh capture therefore shows the left eye the right eye's picture, shifted by the eyes' disparity and frustum: a
   sideways jump in the left eye only, the right eye unchanged. ME3's renderer has a 3-present tolerance for this
   (`kStaleCapturePresents`), ME2's none.
2. **The capture point** (`src/halcyon/le2/d3d_capture.cpp`, the clear hook): pass 0 is snapshotted at the second
   confirmed "pass opening" (two consecutive scene clears) of a present. Its own history ([CLEARGROUP], Bekenstein
   2026-08-01) records that an extra render pass moved that point and gave a flicker on alternating frames. The game's UI
   passes in menus are the natural suspect, unconfirmed.
3. **The `[STEREODEAD]` NO-OP bursts** (the engine renders nothing for ~21 frames, about 50 times a minute, pass 0's Draw
   ~0.2 ms): 698 in the report's session, 446 of them in gameplay (gm 0), 250 in conversations. They do take the
   fallback, but the owner sees nothing in gameplay, and on the fake headset in gameplay none of 35 snapshots had the two
   eyes identical with or without a hold: **not the cause, or not alone.**

## Fake-headset runs (2026-12-02, the owner's render size 4352x2448)

- Start screen, symmetric eyes: 24 snapshots in 3 bursts, both eyes identical from shot to shot (the menu scene static).
- Gameplay (VR Shepard's Save 4), `sfrHoldPair` 0/1/0: 35 snapshots, the eyes never identical (mean difference 10.0-10.1).
- Start screen, a Quest 3's eyes replayed (`-Fovs`), the counter below: 2 fallback frames in the first second after the
  3D screen came up, then none for 30 s. **The fake headset does not show the mechanism**; the owner's runtime (Virtual
  Desktop, a Quest 3, its frame timing) is the difference left.

## What is in the code (`[MEVR]` seams, research/108)

- `[MEVR-LEFTEYE]` in `MELE2VR_Log.txt`: each second in which any SFR frame's left eye took the fallback, how many of how
  many frames, in how many runs, how many held, on which screen (3D or world), the stereo mode and the game mode.
- `[Performance] sfrHoldPair` (default **0**): 1 shows the last real pair again in a burst where the engine rendered
  nothing (left eye on its last capture, the pair's tag held by `SourceTag`), at most ~1 s. Off until (1)-(3) are settled.
- `[STEREODEAD] recovered` now says how many burst frames were held.

## The owner's headset (2026-12-02 23:36-23:54, build 0.5.0+e9ae72043f, Virtual Desktop, a Quest 3)

The owner saw the flicker on the start screen (3D screen, gm 7, mode 0) in both sessions below.
- `[MEVR-LEFTEYE]`, the first session (23:36-23:37, about a minute of the start screen): 2 fallback frames in the first
  second after the screen came up, then none; in gameplay 1 frame at the level's start. **Mechanism (1) is ruled out**, and
  the gameplay NO-OP bursts don't take the fallback either (their captures still land).
- `[CLEARMAP]` with `MELE2VR.ini [VR] Diagnostics = 1` (the second session, 23:52-23:54): the start screen's frame is 6 clears
  every present (`@0 @0 @1 @64~ @65`: pass 0's pair and a single, pass 1's pair with the capture `~` at its second clear, a
  single), never `CHANGED` after the first second. **Mechanism (2) is ruled out**: the capture lands on pass 0's composite.
- Six snapshots of the live session over 21 s: the eyes' sources, the screen's two quads and the UI layer unchanged from
  shot to shot (sources and quads 0.3-0.6 of 255, the UI layer byte-identical); the full eye views moved together with the
  head. **No picture we produce jumps in one eye.**

What is left is the presentation, frame by frame, of the start screen: `plugin/SequelCinema.cpp` submits it as two quads,
`XR_EYE_VISIBILITY_LEFT` and `_RIGHT`, with the same pose and size and a crop rect per eye (`cine_screen::QuadsNow`), plus the
UI's own quad 0.5 m in front (`uiForwardM`), over the backdrop's projection layer. Candidates: the left quad's rect or the
layer set changing between frames (no log says), or the runtime's handling of a left-eye-only quad (Virtual Desktop; the
fake headset's SteamVR never shows it). The dialogue wheel case fits only if its presentation shares the cause (its quad is
`XR_EYE_VISIBILITY_BOTH`).

## Next

1. Done (above): no fallback frames, a steady capture point.
2. A per-second record of the screen's submission on ME2 (each eye's rect and pose, the layer count and kinds, frames the
   screen was not drawn) and one more look at the start screen; or an A/B that draws the screen's two eyes as one stereo
   projection layer instead of two eye-only quads, which separates our submission from the runtime's handling.
3. `MELE2VR.ini [VR] Diagnostics` was turned on for this (backup `%LOCALAPPDATA%\MEVR\MELE2VR.ini.before-diagnostics`): put
   it back to 0 when the investigation is done.
