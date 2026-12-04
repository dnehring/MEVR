<!-- SPDX-License-Identifier: MIT -->
# 112. The eye-pair check: a picture problem in one eye only, judged by script

Status: built 2026-12-03 (`tools/eye-pair-check.py`, `tools/eye-burst.ps1`, the `-EyeBurst` switch of
`tools/le2-halcyon-run/conversation-walk.ps1` and `tools/conversation-sweep.ps1`, ctest `mevr-eye-pair-check`); run once on ME2
on the fake headset (section 5).

## 1. Why

The owner's report `2026-12-02-221705-LE2` (`tools/mevr-reports.ps1 -Show 2026-12-02-221705-LE2`; BioP_Procer, Lazarus):
at the dialogue wheel of the intro scene "my left eye kind of shimmers between left and right, when my right eye is very
stable". [research/108](108-me2-left-eye-flicker.md) investigated the same flicker (the start screen too, "the menus-based
systems", not regular gameplay) and ruled out two mechanisms on the owner's headset; it ends with "no picture we produce jumps
in one eye" from six snapshots judged by hand. Before this note no tool could judge that unattended: `tools/eye-diff.ps1` is
ME1-only and compares the two eyes' D3D11 call streams for performance; `tools/stereo-check.py` measures the disparity of one
snapshot. The eye-pair check judges a burst of snapshots, one eye against the other, and says so in a JSON verdict and an exit
code, so a sweep can run it at every scene's wheel with no agent watching.

## 2. What a snapshot holds (the input)

`tools/snapshot.ps1` (the host's test loop, `plugin/TestLoop.cpp`, on all three games: ticked by `plugin/Halcyon.cpp` on LE1,
`plugin/HalcyonLe2.cpp` on LE2, `plugin/HalcyonLe3.cpp` on LE3; the images taken at each swapchain's release through the
session functions `HalcyonBridge.cpp` / `HalcyonSequelBridge.cpp` wrap) writes into `%LOCALAPPDATA%\MEVR\snapshots`:

- `<stamp>-left.png`, `<stamp>-right.png`: each eye's projection image with the mod's quads drawn in at their poses (what the
  compositor would show, composed by us), `<stamp>-left-world.png` / `-right-world.png` the world alone where a quad covered it;
- `<stamp>.json`: `eyes[]` (file, size, the pose and field of view the eye was submitted with), `head` (valid, orientation,
  center, `leftEye` / `rightEye`: the located views of that frame), `layers[]` (every submitted layer: a projection view per eye
  with its pose and fov; each quad with its name, `rect`, `pose`, `size`, `eyeVisibility` 0 both, 1 left, 2 right), `tag`,
  `frame`, the mod's state.

The tag is only in the JSON (not in the file names). A burst is N snapshots `-Interval` seconds apart; each waits up to 6 frames
for every layer's image to be released once (`kMaxArmedFrames`), so the two eyes of one snapshot come from the same headset
frame.

## 3. What the check measures (`tools/eye-pair-check.py`)

All pictures are read as grey (luma, 0-255), box-reduced to 320 pixels across with the height set by the eye's field of view
(square tangent pixels: the game's 16:9 eye images cover a near-square field). Steps:

1. **Frames kept**: the largest group of snapshots whose head pose is within `HEAD_STILL_DEG` 0.25 deg and `HEAD_STILL_MM` 3 mm of
   one frame; the rest are dropped with the reason (`frames.dropped`). Fewer than `MIN_FRAMES` 3 kept: **unusable**, exit 2.
2. **one-eye-unstable**: per eye, the mean absolute difference between consecutive kept frames ("change", grey levels), and
   per tile of an 8 x 8 grid. A finding when the larger is at least `UNSTABLE_FLOOR` 1.0 and the ratio
   `(a + 0.25) / (b + 0.25)` is at least `UNSTABLE_RATIO` 3. The scene's own motion (a talking face) changes both eyes alike;
   `worstTiles` names where the unstable eye changes most against the other (boxes in that eye's own image pixels).
3. **eye-swap**, in two spaces: `raw` (each eye's picture as it is: one render copied into both eyes, research/108's
   `[STALEEYE]` fallback) and `view` (both eyes resampled onto one angular grid over the field they share, the right eye's
   turned into the left's frame: the other eye's VIEW drawn in this eye's field). Per space: each eye's typical picture (the
   median of its frames farthest from the other eye's median), their separation `S`; a frame is swapped when `S >=
   SWAP_MIN_SEP` 1.0, its distance to its own typical picture is at least `SWAP_OWN_FRAC` 0.5 x S and its distance to the other
   eye's is at most `SWAP_RATIO` 0.5 x the first. A far flat view (S under 1.0) is "too alike to judge".
4. **one-eye-dark**: one eye's mean at most 3 while the other's is at least 15, in any frame.
5. **one-eye-only**: on the shared angular grid (256 across), every 16 x 16 tile with content (spread at least 8) is looked
   for in the other eye along a horizontal disparity window of -0.15..+0.25 tangent units (near content to 0.26 m for 64 mm
   eyes, a convergence shift the other way), +-2 px vertically; each 8 x 8 quarter at its own best shift (a tile across a
   depth edge has two disparities). Unmatched: at least 3 quarters with content whose best mean difference is at least 0.5 x
   their spread and 6 grey levels. A finding when a tile is unmatched in at least half the frames and corroborated: the other
   eye has nothing there (flat), or the other eye's tiles at the same place (+-1 tile) are unmatched too. The corroboration is
   what keeps half-occlusion out: at every depth edge each eye sees a strip of the far wall the other can't (the left eye left
   of a near face, the right eye right of it), unmatched in one eye only; the synthetic stable pair had 5 such tiles before the
   rule, none after. Content drawn in one eye over a textured world hides the world there, so both eyes flag that place; the
   finding names the eye with the sharper unmatched content (a UI, a quad's text) and lists the other's tiles.
6. **eye-pose-unstable** (from the JSON): each projection view's submitted pose relative to the located eye of that frame
   (`head.leftEye` / `rightEye`) and its fov, over the kept frames: more than `EYE_POSE_MM` 1 mm, `EYE_POSE_DEG` 0.1 deg or
   `EYE_FOV_DEG` 0.05 deg off its median. This is what the runtime reprojects with, which no snapshot pixel shows.
7. **quad-pose-unstable** (from the JSON): each quad (by name, eyeVisibility and order) over the kept frames: its pose's spread
   (`QUAD_MM` 2 mm, `QUAD_DEG` 0.2 deg), its crop `rect` and its `size`. A finding only for a quad seen by one eye
   (eyeVisibility 1 or 2: the 3D cinema screen's pair, `plugin/SequelCinema.cpp`) that changes while its other-eye partner
   holds. `layerSets` lists the distinct layer sets the snapshots submitted (a layer that comes and goes).

The verdict is the first kind found in the order eye-swap, one-eye-dark, one-eye-unstable, one-eye-only, eye-pose-unstable,
quad-pose-unstable (`verdicts` lists all); `clean` when none. Each finding has `kind` and `verdict` (the same word), `eye`, a
`detail` sentence and, for the picture kinds, `worstTiles` or `stamps`.

How the thresholds were chosen: on the synthetic eyes of `tests/EyePairCheckTests.py` (a Quest's asymmetric fields, 54 deg out
and 40 in, a far textured wall and a near panel 0.08 tangent apart, noise of each eye's own and an animation both share) the
stable pair's change is 1.33 / 1.33 (ratio 1.00), the alternating eye 5.6 against 1.4 (x3.6); a swapped frame is 0.02 (raw)
and 0.11 (view) as far from the other eye's picture as from its own, the unswapped frames 4.5 or more; matched tiles measure
0.05 (median) and 0.09 (90th percentile) of their spread, the half-occluded strips up to 1.7 in single tiles, a checker patch
in one eye 0.7-1.0. On ME2's own snapshots (section 5) the clean eyes' change ratio was 1.00-1.01, the unswapped frames at the
wheel 5.4 or more, the wheel's matched tiles 0.11 (median), 0.30 (90th percentile), 0.67 at most. The thresholds sit between;
each is a named constant at the top of the script with these numbers beside it.

The snapshot also lists each eye's source and copied images as quads (`source-left`, `copied-right` ...: not located, size 0,
a zero orientation) for their PNGs; they were never submitted and are left out of the pose checks and `layerSets` (the first
in-game run read them as quads turning 180 degrees).

## 4. How to run it

```powershell
# A burst now, in whatever game the lock holder runs (the head held still; -Holder refuses another holder's game):
powershell -NoProfile -File tools\eye-burst.ps1 -Count 8 -Interval 0.25 -Tag wheel -Holder <you> [-Out <folder>] [-Layer world]
#   prints "eyes: <verdict> (...) | n of m snapshots | change L a R b (xr)"; <Out>\eyes.json, <Out>\eyes.txt; exit 0/1/2

# The check alone, on snapshots already taken (stamps, JSON files or folders; --tag, --since select):
python -I tools\eye-pair-check.py --tag eyes-wheel --since 2026-12-03T19:00:00 --out C:\temp\eyes.json
python -I tools\eye-pair-check.py 2026-12-03_19-01-02-345 2026-12-03_19-01-02-901 2026-12-03_19-01-03-412

# ME2 / ME3 scenes (an open stretch: prep.ps1, launch.ps1, load.ps1 by the holder): the burst at the first wheel
powershell -NoProfile -File tools\le2-halcyon-run\conversation-walk.ps1 -Holder <you> -Game LE2 -Start a -EyeBurst ...
#   <run folder>\eyes.json and eyes.txt; findings.txt ends with "eyes: <verdict> (...)" ("eyes: not taken (...)" without a wheel)

# ME1's sweep: the burst at each scene's first wheel
powershell -NoProfile -File tools\conversation-sweep.ps1 -Plan plan.json -EyeBurst
#   <Out>\eyes\<conversation>.json and .txt; results.jsonl's record gets "eyes": {verdict, verdicts, exit, file, line}
#   (verdict "not-taken" when no wheel came up)

# The synthetic tests (ctest mevr-eye-pair-check, about 35 s):
python -I tests\EyePairCheckTests.py
```

What to verify after a run: `eyes.json`'s `frames.used` is the burst's count (else read `frames.dropped`), `swap.raw.judged`
and `swap.view.judged` are true (else the eyes were too alike to tell a swap), `oneEyeOnly.tilesJudged` is in the hundreds,
and for a finding open the `worstTiles` boxes in the named snapshots' PNGs.

## 5. The in-game run (ME2, the fake headset, 2026-12-03)

Holder `eyes`, 18:45-18:58, the run lock's cap kept. SteamVR's null driver (2824x2880 at 90 Hz, symmetric +-45 degree fields:
not a Quest's), the main checkout's `build-trilogy` installed by `prep.ps1 -BuildDir`, the scripts from this change. The driver
(a scratch script, not committed) did, in a `try` with `finish.ps1 -Holder eyes` in its `finally`:

1. `prep.ps1 -Holder eyes -Tag eyes -BuildDir <main>\build-trilogy`, `launch.ps1 -Holder eyes`;
2. at the start screen: `eye-burst.ps1 -Tag start -Holder eyes -Out <session>\eyes-start`;
3. the owner's scene from `tools/conversation-audit-set-le2.json`'s `LE2:procer_vixen_intro_d`: `python -I
   tools\le2-halcyon-run\lazarus-fixture.py %LOCALAPPDATA%\MEVR\beta-fixtures\ME2\lazarus-90-shuttle-bay.pcsav
   <ME2 saves>\John_32_Vanguard_261126_4c6fa39\Save_0991.pcsav --state 100`, `load.ps1 -Save
   John_32_Vanguard_261126_4c6fa39\Save_0991.pcsav` (it refused its receipt, "no observed identity transition plus matching
   descriptor and stable gameplay within timeout": the fixture lands in the scene's lead-in; `game-watch.ps1 -UntilWorld` saw the
   world drawn), then `conversation-walk.ps1 -Holder eyes -Game LE2 -Start a -Before 'mevr instances
   SFXGame.SFXPawn_PlayerVanguard','mevr setloc 0 5290 -16896 1331','sleep:2' -FaceYaw 180 -Pitch -15 -Seconds 75 -PushS 0.8
   -Wheels 1 -Tag eyes -EyeBurst` (in-process, the arrays as arrays): the scene began at 18:54:54 "shown in the world, first
   person", its first wheel ("That your idea of due process?" / "Okay, what happens now?" ...) came up at 18:55:12 and was held
   46 s for the burst;
4. after the walk handed the conversation back (`mevr convo world auto`: the shipped default puts the rest of it on the 3D
   cinema screen): `eye-burst.ps1 -Tag gameplay -Holder eyes -Out <session>\eyes-gameplay`.

| Where | Snapshots | Change L / R (ratio) | Eyes apart raw / view | One eye only | Poses, quads, layers | Verdict |
|---|---|---|---|---|---|---|
| Start screen (game mode 7, the 3D screen: `quad0` left eye only, `quad1` right eye only, eyes 1224x1224) | 8 of 8; 0.25 s, then 2.3-2.5 s apart | 0.05 / 0.05 (1.00) | 1.23 / 1.13 | 464 tile looks, none steady | eye views 0.0 mm, 0.000 deg, fov 0.000; `quad0` / `quad1` still, crop rects `[43,12,4309,2424]` / `[0,12,4309,2424]` in every frame; one layer set | clean |
| Procer wheel, in the world, first person (game mode 5, eyes 4352x2448) | 6 of 8 within snapshot.ps1's 41 s (0.29 s, then 6.2 s apart); the last two came later | 0.72 / 0.71 (1.01); all 8: 0.58 / 0.57 (1.01) | 12.87 / 12.40 | 1546 tile looks, 1 steady per eye, neither corroborated | eye views still; `hud`, `convosub`, `wheel` all both-eye; `convosub` (the subtitle) moved 74 mm and took 4 sizes, both eyes alike; one layer set; no eye-only layer | clean |
| The same conversation on the 3D cinema screen (game mode 5, eyes 1224x1224) | 8 of 8; 0.29 s, then 4.5-4.8 s apart | 1.06 / 1.04 (1.01) | 1.31 / 1.20 | 428 tile looks, none steady | as the start screen: `quad0` / `quad1` still, the same rects; one layer set | clean |

The head was bit-for-bit still through each burst (0.000 deg, 0.0 mm); no frame dropped. At the wheel every unswapped frame
was 5.4 or more times nearer its own eye's picture than the other's (a swap is 0.5 or less).

**The snapshots do not show the shimmer.** In all three places the left eye changes exactly as much as the right, no frame of
either eye looks like the other eye's picture or view, nothing is drawn in one eye only, and the submitted eye poses, fields of
view, quads, crop rects and the layer set are the same in every snapshot. On the fake headset, nothing we submit shimmers in
one eye at the wheel (in the world), on the start screen or on the 3D screen: the same answer research/108 reached from six
snapshots of the owner's start screen, now by script and with numbers.

What the run also showed: on ME2 a snapshot writes every layer as a PNG (at the wheel eight 4352x2448 images, about 77 MB), so
after the first two a burst samples one frame every 2.3-6.3 s, not every 0.25 s; `eye-burst.ps1` now waits `20 + Count x
(Interval + 8)` s (snapshot.ps1's default of 3 s each gave up at 6 of 8).

## 6. What the check can and cannot see

- It sees what the mod submits: each eye's projection image and our quads composed at their submitted poses, frame by
  snapshot. A fault in an eye's image (the other eye's picture, a stale or dark eye, content in one eye) and in the
  submitted poses, fields of view, crop rects and layer sets is in its reach.
- It does not see the runtime's composition: a snapshot composes the layers itself, so a runtime that draws a left-eye-only
  quad differently from frame to frame (Virtual Desktop's handling, research/108's last candidate), its reprojection (ASW,
  motion smoothing) or the display's own timing never shows. The JSON check catches what we hand the runtime that would make
  it do so (a moving pose, a changing rect), not what it does with a steady one.
- It samples: a snapshot is one frame, and on ME2 they come 2.3-6.3 s apart after the first two (section 5). A fault on a
  fraction p of the frames shows in at least one of N snapshots with a chance of about 1 - (1 - p)^N: on every other frame
  (research/108's capture point, mechanism 2) 8 snapshots all but surely; [research/108](108-me2-left-eye-flicker.md)'s
  `[STEREODEAD]` bursts (21 frames about 50 times a minute at 90 Hz, p about 0.19), had they taken the fallback, 82% of the time
  for 8; a one-frame glitch a second (p = 1/90) only 9% of the time; a fault only in the first second of a screen (108's two
  `[STALEEYE]` frames) practically never. A lighter snapshot (the two eye images only) would sample faster: a host change
  (`plugin/TestLoop.cpp`), not made here.
- It needs a still head (the fake headset): in a person's headset pass `-HeadDeg 1 -HeadMm 10` (the check's `--head-deg`,
  `--head-mm`) or most frames are dropped.
- The eyes must differ enough to tell a swap (`swap.*.judged`): a far, flat view or a flat menu in both eyes is not judged.
- one-eye-only needs texture: content in one eye over a flat area of the other is caught (flat), but a quad as flat as its
  background is not; half-occlusion at depth edges is ignored by design (section 3, step 5), so a one-eye thin line beside a
  near object can be missed.

## 7. Relation to research/108

[research/108](108-me2-left-eye-flicker.md) found three mechanisms that could put a sideways jump in the left eye only, ruled
out (1) and (2) on the owner's headset by log counters, and left the presentation of the start screen's two eye-only quads
(the runtime's handling, Virtual Desktop) as the candidate. What this check sees of each:

- **(1) `[STALEEYE]`** (the left eye gets the backbuffer, the right eye's picture, and in life-size mode 2 both eyes declare
  pass 1's frustum): `eye-swap`, raw (the synthetic frame measures 0.02), and `eye-pose-unstable` (the left view's submitted
  pose jumps 64 mm to the right eye's). Seen when a fallback frame is among the snapshots; 108's counter `[MEVR-LEFTEYE]` in
  `MELE2VR_Log.txt` counts every one and stays the tool for this mechanism.
- **(2) the capture point** moved by an extra pass (a flicker on alternating frames): `one-eye-unstable` (the synthetic
  alternating eye x3.6) or `eye-swap`, view; a burst catches an every-other-frame fault all but surely.
- **(3) `[STEREODEAD]`** bursts: if a burst took the fallback, `eye-swap` raw as (1); 108 found that on the owner's headset
  they don't.
- **108's open candidates**: "the left quad's rect or the layer set changing between frames" are in reach (`quad-pose-unstable`
  judges each one-eye quad's pose, size and crop rect against its partner; `layerSets` lists every layer set): on the start
  screen and the 3D screen of section 5 they held in every snapshot. "The runtime's handling of a left-eye-only quad" is out
  of reach of any snapshot (section 6).

Does the check see what 108 describes? It sees mechanisms (1)-(3) whenever one falls on a sampled frame, and our side of the
quad candidate; it saw none of them on the fake headset, as 108 saw none by hand on the owner's. One thing is new: at the
wheel **in the world** (the owner's report's case: first person, BioP_Procer) the submitted frame has no eye-only layer at
all: the two projection views and the `hud`, `convosub` and `wheel` quads, every one for both eyes. 108 already doubted that
the wheel case shared the start screen's cause; the snapshots' layer list confirms it: if the owner's wheel shimmer happens in
the world presentation, an eye-only quad cannot be its cause, and our submitted pictures and poses there are steady. What is
left lies between our submission and the display (the runtime's reprojection and composition on the owner's Virtual Desktop,
his frame timing), which only his headset shows. The owner said no single frame shows it and it needs watching over time
(108, "The reports"): a check of single frames sees such a fault only where it differs between the sampled frames of one eye,
and here none did.

**Next** (needs the owner, `notes/headset-checklist.md` section 8): at the Procer wheel in his headset, while the shimmer shows,
an agent runs `tools\eye-burst.ps1 -Count 16 -HeadDeg 1 -HeadMm 10 -Tag owner-wheel -Holder <agent>` with the owner holding his
head still for a minute. Clean: our submission is steady there too and the shimmer comes from the runtime's side; an A/B like
108's for the screen (a presentation change at the wheel, as options for the owner first) would then be the way to separate
the two. A finding: it names the eye, the frames and the tiles.
