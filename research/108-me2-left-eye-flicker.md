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

## Next

1. The owner, with this build: the start screen for 30 s and the dialogue wheel once; read `[MEVR-LEFTEYE]`. Many
   fallback frames in short runs on those screens and none in gameplay = cause (1) through (2): fix the capture point for
   UI frames (or ME3's tolerance), then A/B. No fallback frames = the flicker is elsewhere (the 3D screen's left quad, its
   crop or pose with the Quest 3's eyes): look there.
