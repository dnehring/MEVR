<!-- SPDX-License-Identifier: MIT -->
# 111. ME1's Chora's Den: high CPU, and microstutter on head turns but not stick turns

Status: both fixes landed (2026-12-03, "The fixes" below), measured on the fake headset; the headset check is on
notes/headset-checklist.md section 6.

## The report

A player (relayed by the owner, 2026-12-03): Chora's Den (the Citadel's club, `BIOA_STA60_05*`) shows high CPU use; turning
with the stick is smooth, moving the head gives microstutters.

## How it was measured

Main `8142e04e` plus the `[MEVR-TAGDEPTH]` diagnostic below, the players' build (`build-mono`), fake headset, John00_96
loaded through the career's quicksave, research/50's spots (`tools/spot-survey.ps1`, the Wards market `-11300 5000 -30650`
with `BioTriggerStream_64`, Chora's Den `-7500 -6900 -31220` with `BioTriggerStream_49`), a full head turn every 10 s
(`make-look-recording.py ... 10`), a stick turn (`make-walk-recording.py --plan stand+turn@0.6:600`, replayed with
`-Inputs`), `perf-monitor.ps1`, `mevr-stack-sampler` on the game and render threads (15 s each), `mevr hair on/off`
alternated twice. The null driver ran the game at 138 fps (frame interval 7.23 ms), not 90: compare work, not frame rates.
Run folder: `%LOCALAPPDATA%\MEVR\sessions\2026-12-03_18-01-57-chora\chora` (local).

## CPU

| Spot (21 / 34 characters within 10 / 25 m at the club) | CPU (fpsVR's) | Game thread | Render thread | GPU | Draws |
|---|---|---|---|---|---|
| Wards market | 3.35 / 4.50 | 2.77 / 3.54 | 2.88 / 3.93 | 4.80 / 5.48 | 635 |
| Chora's Den | 3.48 / 5.70 | 4.54 / 5.68 | 2.99 / 3.84 | 4.39 / 5.02 | 746 |

(median / p90 ms). The process used 9.8% of the machine; the busiest thread 75% of a core, the next 48%. Every thread is well
inside the 11.1 ms frame on this machine; the club costs the game thread about 1.8 ms more than the market (2026-11-21: 4.4).
A player's slower CPU scales these numbers, so a busier game thread is what such a player meets first.

**Our share of the game thread at the club** (7,760 samples, resolved with the build's PDB):

- The mod's tick (`MevrModTick`): 21.5% of the samples. **`hair::Tick` alone 10.4%**, nearly all of it in `FindPeople` ->
  `SoftTissueOrRigged` (`Hair.cpp`): for every pawn in range without a hair mesh (the asari dancers), every tick, it reads the
  body's whole reference skeleton and lower-cases each bone name (`HasSoftTissueBones`) and builds the mesh's path string
  (`BodyStandInFor`, `ShareForPath`). Nothing there changes within a level. At about 7 ms of wall a tick that is roughly
  0.7 ms a tick, the largest single cost of ours at the club. `arm_ik::Tick` 3.0%, `screen_reticle::Tick` 1.0%, the rest
  small.
- `mevr hair off` changes nothing measurable (game thread 4.64 / 4.64 on, 4.54 / 4.60 off): it stops the simulation, not the
  search, so the search runs either way.
- Our hooks inside the engine's tick (inclusive of the engine work they wrap): Halcyon's ProcessEvent hook (`pchud.cpp`) 5.6%,
  `bone_pose`'s UpdateSkelPose hook 4.2-6.6%, selection gaze 1.6%, body bounds 1.4%. Halcyon's `HookFViewportClientDraw` (8.7%)
  is the engine's own draw beneath it.

**Proposed fix (cheap, no behaviour change):** cache `SoftTissueOrRigged` / `HasSoftTissueBones` (and `HasHairBones`) per
skeletal mesh asset, cleared where `hair::Tick` already clears its per-level state (`world != gWorld`) and when the settings
change (`ShareForPath` reads them). Check: the same stacks, `hair::Tick` should fall from about 10% to under 1%.

## Head turns against stick turns

The frame timing is the same under both (frame interval median 7.23 ms, p90 7.45; the render thread's work 3.14 against
3.08), so the stutter is not a slow frame. It is the pose the frame is tagged with.

Halcyon LE1 tags a gameplay frame with the head pose `poseTagDelayFrames` (2.0) presents back
(`xr_session.cpp`, the delayed tag; dialled in the headset on 2026-07-12). Its own comment says that constant is only right at
the frame rate it was dialled at; the conversation lane uses the exact pose instead (the pair's own arm, captured with its
textures since `[CAPTUREPOSE]` 2026-08-12). Gameplay kept the constant because the exact tag shook in the headset on
2026-08-11, when the submit still read the arm live and raced the next render: the race `[CAPTUREPOSE]` removed the next day.
Gameplay was never tried with the captured arm.

`[MEVR-TAGDEPTH]` (new, `MELEVR_Log.txt` every 10 s; a diagnostic, the tag is unchanged) counts, for each fresh gameplay pair,
how many presents back its own arm is, and how far the dialled tag is from that pose while the head turns:

| Where | Drawn 1 / 2 presents back (of ~1,390 pairs in 10 s) | Tag off the drawn pose, head 0.26 deg a present |
|---|---|---|
| Chora's Den, head turn | 1,031-1,130 / 257-367 | mean 0.20 deg, max 0.6-1.0 |
| Chora's Den, while sampling stacks (CPU loaded) | 950-959 / 11-113 | mean 0.31-0.37, max 1.3-1.9 |
| Wards market, head turn | 1,169-1,217 / 173-222 | mean 0.22, max 0.7 |

- The real depth is **not constant**: from one frame to the next a pair was drawn one or two presents back, in a mix that
  shifts with the CPU's load. A fixed tag is right on the frames whose depth it matches and one present of head motion off on
  the others, so the compositor's correction jumps between 0 and one present's head turn: a microstutter that grows with head
  speed and is absent with the head still. A stick turn moves the pixels, not the tag, so it stays smooth. That is the
  report's pattern.
- On the fake headset at 138 fps most pairs were one present back; at 90 Hz in a headset the mix will differ (2.0 was
  dialled smooth there in July). The headset's own `[MEVR-TAGDEPTH]` lines will say how it splits.
- Two windows show a max of 100-120 deg: the replayed recording's loop wrapping, not the game.

**Proposed fix:** tag gameplay pairs with their captured arm's pose (the conversation lane's exact path) whenever the arm is
in the ring, the dialled delay only as the fallback; a switch to A/B it in the headset. With it the tag error is zero by
construction; the headset decides whether it looks smooth (the 2026-08-11 failure was the race, now gone).

## The fixes (2026-12-03)

1. **`game/Hair`**: `SoftTissueOrRigged` and `HasHairBones` answer from a map per skeletal mesh asset, cleared with the
   settings' re-read (once a second) and at a level change. And `Club()`, which walked every object (about 180,000 in the
   Citadel) once a second while a club level was loaded, now walks them only when the loaded levels' signature changes (a
   level streamed in or out). Nothing the player sees changes.
2. **The gameplay pose tag** (`xr_session.cpp`, `[MEVR]`): a gameplay pair is tagged with its own arm's pose, as conversations
   are, unless the cinema screen is up (its head-locked anchor needs the delayed path). `[Performance] gameplayExactTag`
   (default 1, read live; `mevr_bridge.h` `GameplayExactTag`, `plugin/RenderLevers`): 0 gives Halcyon's dialled delay back.
   `[MEVR-TAGDEPTH]` now reports both the dialled tag's error and the sent tag's.

Measured the same way (same save, spot, recordings; run `2026-12-03_18-38-49-chorafix`). **Other sessions' builds were
compiling throughout** (the game ran at 35-78 fps, its game thread 11.2 ms), so this run's millisecond figures are no timing;
the shares and the tag errors are:

- `hair::Tick`: **0.5% of the game thread's samples** (10.4% before); the mod's whole tick 14.9% (21.5%).
- `[MEVR-TAGDEPTH]`, head turn, `gameplayExactTag` 1 / 0 / 1 in 23 s steps: with 1 the sent tag is **0.00 deg off the drawn
  pose (max 0.04)** in every window; the dialled tag in the same windows 0.47-1.03 deg mean, max 1.4-4.4. With 0, sent =
  dialled (0.47 mean, max 2.3). Under this load nearly every pair was drawn one present back, so the dialled tag was off
  on almost every frame.

## Issue #3: the same jitter on 0.5.0, and the wedge ruled out (2026-12-04)

GitHub issue #3 (a player's report from the menu on 0.5.0 = `79078d45`, a Windows Mixed Reality headset through SteamVR, an
RTX 4080; a +1 from a second player who says 0.4.0 was smooth): on the Normandy turning with the stick is smooth, turning the
head jitters. 0.5.0 has `otherEyeWedge` (`8b424c27`) and the dialled tag; it does not have `gameplayExactTag` (`219b68ba`).
The owner suspected the wedge.

A/B on the fake headset, the installed `219b68ba` with `gameplayExactTag = 0` (0.5.0's tag), Chora's Den, the 10 s head
turn looped, `otherEyeWedge` 0/1 in three rounds of 20 s probes (session `2026-12-04_12-15-34-issue3wedge`, local). The fake
headset ran at about 30 fps (gotchas/fake-headset-thirty-fps-gpu-idle-clock) and the machine grew busier after round 1,
so only round 1 compares cleanly:

| Round 1 | Render thread busy, median / p90 ms | Frame interval median |
|---|---|---|
| `otherEyeWedge = 0` | 3.51 / 4.54 | 33.54 |
| `otherEyeWedge = 1` | 3.45 / 4.44 | 33.49 |

Rounds 2 and 3 rose together for both values (4.08 / 6.78, then 7.27 / 7.11): the load, not the lever. The wedge's own line:
1.8 query passes a frame, about 24 query draws (42-53 boxes) tested, 0.1-0.3 queries a frame answered visible. It changes
what a handful of occlusion queries say and costs nothing measurable; it is not the jitter. (Overturned for busy places by
the owner's headset in the Presidium, "The wedge in the owner's headset" below: the fake headset at 30 fps and Chora's Den's
0.1-0.3 forced boxes a frame hid it.)

`[MEVR-TAGDEPTH]` in the same run: 92-97% of pairs drawn one present back, so the dialled tag (2.0) was off the drawn pose by
1.1-2.0 deg mean (max 3.8-20) on nearly every frame, with the head at 1.2-2 deg a present. With `gameplayExactTag = 1` the tag
sent was 0.00 deg off (max 0.04; one window 0.15 / 3.95 at the switch). So the issue's gameplay jitter is research/111's tag
mismatch, fixed on main by `219b68ba` and not in 0.5.0. Why 0.4.0 felt smoother to the second player isn't measured (0.4.0
has no `[MEVR-TAGDEPTH]`): any change in the render thread's timing moves the split between one and two presents back.

Not explained by the tag: the reporter also sees the stars of the 3D screen's backdrop jitter in conversations. The backdrop
(`plugin/CinemaBackdrop`) is drawn and declared with the frame's own located views, so a tag can't shake it; on the screen the
cause would be frame pacing on that runtime (WMR through SteamVR). The report's zip (`reports/2026-12/2026-12-04-e1a34308...`)
wasn't readable from this machine: the relay's Blob store takes OIDC only in production, and the development credentials get 403.

## The owner's headset with the fix: the jitter is still there (2026-12-04)

The owner reproduced the issue's pattern (stick turns clear, head turns "incredibly jittery") at 14:33-14:41 on the installed
`a9c27c72`-dirty build, which contains `219b68ba`: Virtual Desktop's OpenXR runtime, a Quest 3, 90 Hz. The log says
`gameplayExactTag = 1`, and every `[MEVR-TAGDEPTH]` window has the sent tag **0.00-0.01 deg off the drawn pose (max 0.05)**,
while the dialled tag would have been 0.27-1.5 deg off (max up to 27). Outside the drop below, `[PRESENTHZ]` was 89.5-90 fps with
a fresh pair every present. So **the tag mismatch is not the (whole) cause on this setup**: the frames are paced and tagged
correctly and the head-turn jitter remains. The section above stands for what it measured (0.5.0's tag is wrong on most
frames), not as the explanation of the jitter. Not yet known: whether the whole world or near things (the gun, hands, the HUD
panel) jitter, and whether it differs on Steam Link.

Separately, the same session dropped to 9-35 fps from 14:36:59 to 14:37:48 after drawing and holstering a weapon at
`BIOA_STA00` (the owner's in-game report `2026-12-04-143745-LE1`, its 30 s recording included), and to about 15-55 fps from
14:39:13 to 14:40:33; it recovered to 90 by itself both times.

## The drawn camera against the declared pose, and what is left (2026-12-04, afternoon)

**`[MEVR-DRAWNCAM]`** (xr_session.cpp; landed 2026-12-08, running only with the developer channels on: a development build, or
`[Debug] requests = 1` in the players' build, `MevrBridge::DevChannels`) checks every fresh gameplay pair end to end:
- it takes the camera eye 0 was drawn with after every view edit (render_hook.cpp `MevrDrawnCamera`, recorded per pair arm);
- it takes the pose eye 0 is declared with (`projViews[0]`);
- it computes world-from-tracking W = declaredᵀ · drawn.

W must hold still while only the head moves: any step moves the whole world in the headset.

| Condition | W's step per pair (mean, max) |
|---|---|
| Fake headset, replayed head turn, 138 fps | 0.006-0.007 deg, 0.04 deg; origin 0 cm |
| Fake headset, game capped at 45 fps by `mevr fpscap 45` (the runtime reprojects) | 0.007-0.008 deg, 0.04 deg |
| The owner's own 30 s of shuttle-bay head motion, replayed | 0.01-0.025 deg |
| A stick turn (the check's control) | 0.13-0.19 deg, as it should |
| The owner's Virtual Desktop sessions (15:45, 15:50, 15:55, 16:02), most windows | 0.007-0.02 deg, max 0.04 deg |
| The PS VR2 on the desk, nobody wearing it (2026-12-08 18:27, build-afw's LE1 with the per-jump log): still, then the replayed turn | still 818-850 pairs a window, ~0 deg; turning 737-778 pairs, mean 0.000-0.002 deg, max 0.01 deg in the second window |

Rare windows on the owner's sessions show steps of up to 2-9 deg and 10-20 cm. These probably come from stick turns and walking: the check didn't yet know the sticks' state. A per-jump log with the sticks' state (`[MEVR-DRAWNCAM-JUMP]`, `pad_merge::StickActiveMs`) is now built and was seen on the PS VR2 on 2026-12-08. In that run it logged one jump: 1.38 deg and 1.0 cm, with no stick, where the replayed turn began. The replay's first pose replaces the headset's own pose, so that step is the replay's, not a stutter. The same run checked `mevr fpscap` on the real headset. At `45` the frame interval's median was 22.16 ms (45.1 fps; the game thread's work 5.59 ms). After `off` it was back to 11.24 ms. **The mod's own camera agrees with the pose it declares** to within a few hundredths of a degree while the head turns.

**Ruled out on the owner's setup:**
- **The per-eye depth layer.** All of the owner's repro sessions on 2026-12-04 ran with `[Stereo.LE1] submitDepth = 1`, left in the settings by the DLSS lane (research/116). Depth went with only part of the frames. With it set back to 0 (16:09 launch), the owner still saw the jitter.
- **Frame rate as such.** The 35-50 fps stretches that afternoon matched builds of other sessions running beside the game: 90 fps until 15:54:54, then a `build-trilogy` build started and the game dropped to about 48 within 8 s. A 30 s probe on a quiet machine (16:02:48, `2026-12-04_16-02-48-owner-headturn`) gave:
  - frame interval 11.12 ms median (89.9 fps), p90 11.50;
  - CPU frametime (poses to submit) 1.55 ms, p90 4.07;
  - render thread work 3.0 ms; game thread 2.5 ms;
  - **GPU 10.77 ms: the pace setter, at 97% of the 11.11 ms period.**

  Frame drops alone would make stick turns judder and leave head turns smooth (the runtime re-aims late frames to the head), the opposite of the report.

**The reporter saw motion outside the cinema screen.**
- Issue #3's report (`2026-12-04-e1a34308`, 0.5.0 `79078d45`, RTX 4080) ran on **SteamVR** with a WMR headset. They described stars jittering during head turns. MEVR draws its own stars on a separate cinema backdrop layer, as the native main-menu capture shows. The report leaves the source of the moving stars unresolved. [Cinema backdrop capture](122-steamvr-menu-head-turn.md)
- The second reporter on the issue sees it on a Bigscreen Beyond with SteamVR, and not on a Quest 3 with VDXR.
- The owner sees it on a Quest 3 with VDXR.

So the next oracle is the compositor's own frame timing (OpenVR `IVRCompositor::GetFrameTimings`: dropped and mispresented frames, reprojection, the compositor's GPU time), read on the fake headset (SteamVR's null driver) with 0.4.0 against 0.5.0. If 0.5.0 makes SteamVR's compositor miss frames that 0.4.0 doesn't, that difference can be bisected on the fake headset without a person. A cheap check in the headset: open the SteamVR dashboard (or Virtual Desktop's own overlay) over the game and turn the head. If the runtime's own panels judder too, the compositor is starved.

## SteamVR's own frame timing in the owner's headset, and why the fake headset can't show it (2026-12-04, 16:13-16:28)

A background OpenVR client read SteamVR's per-frame compositor timing (`IVRCompositor::GetFrameTimings`, interface `_027`, through SteamVR's installed `openvr_api.dll`) while the owner turned their head. The setup was a Quest 3 through Virtual Desktop with SteamVR as the OpenXR runtime, at the Presidium. The frame wait was late ("auto: a streamed Meta headset").

**30 s, 2,690 compositor frames at 90 Hz:**
- **The compositor dropped 0 frames.** Its GPU time was 1.1 ms median, 1.9 p90. The compositor itself is not starved.
- **Mispresented frames** (an app frame shown on a refresh other than the one it was predicted for):

  | Head | Frames | Mispresented |
  |---|---|---|
  | Turning (over 30 deg/s, the compositor's HMD angular velocity) | 333 | 19 (5.7%) |
  | Still (under 10 deg/s) | 2,137 | 14 (0.7%) |

- **SteamVR's prediction horizon** (`VRCompositor_PredictionMask`) moved between 0, 2 and 3 frames. In the two seconds with the most turning it changed 9-22 times a second, and there were 13 mispresents a second. With the head still it rarely changed. (The 0xF00 bits overlap the motion-smoothing flags in this header and were not read as throttle.)
- The app's frame calls were irregular: `m_flClientFrameIntervalMs` was 9.5 ms median, 0-17 ms, against an 11.1 ms period.
- In the owner's in-game report `2026-12-04-161738-LE1`, fpsVR read about 12 ms CPU frametime and 1-1.2 ms GPU.

**A frame shown one refresh off its prediction carries a head pose 11 ms out of date.** Unevenly during a head turn, that reads as jitter. With the head still, or during a stick turn, a late frame shows nothing wrong. This matches the report.

**The fake headset can't reproduce this measure.** The same reader on the null driver (session `2026-12-04_16-23-44-mispresent`, Chora's Den, the same four phases) found the null compositor running about 139 frames a second. It reports nearly every frame as dropped and mispresented in every phase, still and stick turn alike, and its prediction never moves. Its counters mean nothing, and its HMD never moves. The comparison needs the real headset.

ME1's frame loop is unchanged from 0.4.0 to 0.5.0. Its one pacing commit, `7b3204fe`, was a refactor whose ME1 compiled code was checked identical. The renderer's other changes in that span are:
- the depth layer;
- the power-effect hold;
- the streamer view;
- the cinema screen's half-rate footage;
- the flat-screen pair refusal.

None of them obviously touches ordinary gameplay frames.

## The wedge in the owner's headset: 0.4.0 against 0.5.0, then otherEyeWedge 1/0/1 (2026-12-04, 16:30-16:52)

**0.4.0 against 0.5.0.** The owner played 0.4.0 in the Presidium, on Quest 3 through Virtual Desktop with SteamVR as the
OpenXR runtime, with the same reader as above. On 0.5.0 (`00b5ba79`), 5.7% of the frames during head turns were
mispresented. On 0.4.0 it was 0.8%, and the prediction horizon held steady. The owner felt it too: there was still some
jitter in the Presidium, but much less of it, and the CPU frame time kept up. `otherEyeWedge` (`8b424c27`) is the only
render-path lever ME1 gained between the two versions.

**What the wedge does in the Presidium.** Its 10 s levers line read about 180 query draws a frame tested. Of those boxes,
14-15 objects a frame were answered visible. That means 14-15 objects drawn in the first eye and replayed in the second that
the GPU would have culled. At Chora's Den the same figure was 0.1-0.3.

**The switch in one game.** The game was installed at 0.5.0+`00b5ba79` with `[Stereo.LE1] submitDepth = 0`. The owner stood in
one place in the Presidium and kept turning their head while the key changed. There were three phases of
40 s: wedge on, off, then on again. The mod's log confirmed each switch within 3 s. The scratch script was `ab-wedge.ps1`
(the reader `vr_timing2.py`, the set-wedge helper), and its CSVs stay local.

| Head turning > 30 deg/s | Frames | App frame shown twice+ | Mispresented | Client interval median / p90 ms | Prediction changes (> 60 deg/s) |
|---|---|---|---|---|---|
| wedge 1 | 1341 | 27 (2.0%) | 28 (2.1%) | 10.32 / 13.11 | 4.7% |
| wedge 0 | 764 | 2 (0.3%) | 12 (1.6%) | 9.53 / 11.56 | 0.8% |
| wedge 1 | 1390 | 30 (2.2%) | 42 (3.0%) | 11.66 / 13.70 | 5.2% |

With the head still, frames shown twice or more were 1.2%, 0.4% and 1.1%. The client interval was 10.10 / 13.01,
9.30 / 10.68 and 9.00 / 11.39 ms (median / p90).

**Reading it.** With the wedge off:
- the app missed its slot about seven times less often during turns;
- the client interval's p90 dropped about 2 ms, back under the 11.1 ms period;
- SteamVR's prediction stopped hopping.

Both wedge-on phases agree with each other. A caveat: the owner turned fast (> 60 deg/s) less in the off phase (243 frames
against 932 and 866). Even so, at 30-60 deg/s, where all three phases have about 400-520 frames, frames shown twice or more
were 0.7%, 0.4% and 2.1%. So the wedge is the 0.5.0 regression in busy places. Its forced-visible objects lengthen the
frame past the period at the moments the second eye's wedge is full, which is exactly while the head turns. The residual
jitter with the wedge off matches 0.4.0's: smaller, and still there.

## The wedge without its cost, and the Presidium's frame at 90 Hz (2026-12-04, 17:16-17:21)

**`otherEyeWedge = 2`** (`plugin/DrawReplay` `SetQueryTap`, `plugin/RenderLevers` `WedgeQueryTap`):
- The second eye's replay already redraws the engine's before-lights occlusion boxes with its own matrix against its own
  depth. It skipped only their queries' `Begin`/`End`.
- For a query the wedge marked, the replay now begins and ends a query of ours (`D3D11_QUERY_OCCLUSION`, pooled, at most
  256) around the same boxes.
- The engine's read of the mark answers with that count when the GPU has it (`GetData`, `DONOTFLUSH`, never waited for),
  and with "visible" when it doesn't yet.
- Umbra's boxes are drawn in the resolve, before the recorded tail, so they aren't replayed and stay "visible" as with 1.
- 0 and 1 are unchanged; 1 is still the default.

**The run.** Session `2026-12-04_17-16-27-wedge2` (local), development build `1fe742f9`+this change, on the fake headset:
- John02's save 89, with the pawn 3 m from `BIOA_STA20_00_DSG` `BioInert_25` (the owner's spot by the hanar, from report
  `2026-12-04-161738-LE1`'s interact lines);
- a Quest 3's eyes replayed (`make-look-recording.py --eye-fovs -54,40,44,-55,-40,54,44,-55`, `replay.ps1 -Fovs`; the null
  driver's symmetric eyes have no wedge);
- a full head turn every 10 s;
- the game held to 90 Hz (`mevr fpscap 90`: the null compositor otherwise runs at about 138 Hz);
- 20 s probes in the order 1 / 0 / 2, two rounds.

| otherEyeWedge | Render thread work, median / p90 ms | Draws a frame, median | GPU span ms |
|---|---|---|---|
| 1 | 7.00 / 9.80, 6.96 / 10.18 | 2994, 2974 | 6.54, 6.48 |
| 0 | 6.95 / 9.39, 7.21 / 9.83 | 2899, 2900 | 6.33, 6.48 |
| 2 | 7.02 / 10.09, 7.45 / 10.25 | 3015, 3026 | 6.50, 6.84 |

**What the wedge does here.** The wedge marked about 10 queries a frame. Of those, the replay tested 3.7. Its own queries
read 2.8 hidden and 0.9 shown, and none was ever not ready. The other ~6 a frame are Umbra's, still answered "visible".
- So 2 removes about 30% of the forced objects.
- Here the whole wedge costs about 85 draws a frame (3%), within the rounds' spread of render work.

**The picture.** Paused, head held 35 degrees right, right eye, `perf-picture-diff.py`:
- 1 against 2: no cell changed, the same as 1 against 1 and 2 against 2.
- 1 against 0: 11 cells changed. A person at the right eye's edge is missing with the wedge off.

So 2 hides only what the second eye's depth hides.

**The Presidium's frame.**
- At about 3000 draws the render thread sets the pace: 7.0 ms of work, p90 about 10 ms (about 1.8 µs a draw).
- Its first eye's render takes 9.9 ms of wall time for 6.3 ms of work. That leaves about 3.6 ms waiting, with about 90
  waiting occlusion reads a frame.
- In the owner's own run the levers line read 8.3-8.8 ms a render (3500 draws). The owner's headset (a streamed Meta) runs
  `earlyFrameWait = auto`'s late wait (`xrWaitFrame at Present ... a streamed Meta headset`); the fake headset runs the early
  one. On the sequels the late wait put the GPU a whole period behind and made exactly these reads spin, and the early wait
  halved the render thread (docs/systems/performance.md). ME1's streamed-Meta default still waits for the owner's Quest run.

So the owner's CPU frame time in the Presidium is mostly the engine's own draws plus GPU waits that the late frame wait
lengthens. It is not the wedge, and not work that can move to the GPU, which waits on the CPU here. The cheapest lever left
to try is `earlyFrameWait = 1` in the owner's headset.

## Every lever at the Presidium spot, and where the render thread's time goes (2026-12-04, 17:33-18:44)

The owner's ask: treat the Presidium as an experiment and turn every lever, since the CPU budget is on a knife edge.

**How.** The same spot, save, eyes and 90 Hz cap as the section above (John02's save 89, `mevr setloc 5984 -1859 298`,
`--eye-fovs -54,40,44,-55,-40,54,44,-55`, `mevr fpscap 90`), a full head turn every 10 s. The lessons of the first two runs
are part of the method:
- **Pause the world** (`console.ps1 pause`; the replay still turns the view). In the first sweep, with the world moving,
  the draws drifted 2400-3700 with the crowd and the head's direction (15 s probes over a 10 s turn), more than any lever
  moved them. Probes are now 20 s, two whole turns.
- **Deploy from a private copy of the build** (`fake-headset-session.ps1 -BuildDir <copy>`). In the second run another
  session rebuilt the shared `build` tree at 17:58: its compilers slowed the probes, and the game hot-reloaded its mod
  (generations 2 and 3), which also dropped `mevr fpscap`. Everything after that was discarded.
- **Wait for a quiet machine before every probe** (no `cl`, `link` or `MSBuild`), and record the count after.
- **Take the run lock by hand** (`run-lock.ps1 -Take`): `fake-headset-session.ps1` does not take it. A run started while
  another session's ME3 run held it deployed into ME1's folder and then left it there; fixed in `716a169f` (the session
  refuses while any trilogy game runs, and its restore no longer stops at a refused `fake-headset.ps1 -Off`).

Sessions (local): `2026-12-04_17-33-12-lever-sweep` (moving world, 16 settings, two rounds),
`2026-12-04_17-49-23-lever-confirm` (paused; round 1 kept until 17:57), `2026-12-04_18-21-25-lever-confirm2` (the clean
run below), `2026-12-04_18-37-55-hostfix` (the host's own costs).

**The clean run** (development build `ab0149b5`+working tree, render thread's work = "busy, without the XR waits", ms):

| Configuration | Median, each probe | p90, each probe | Draws |
|---|---|---|---|
| base (owner's levers; BIOEngine.ini as shipped) | 6.06-6.64 over 10 probes (median 6.2) | 7.97-8.89 (median 8.6) | 2776-2897 |
| `minScreenRadiusPx = 16` (owner has 4) | 5.94, 5.65 | 7.88, 7.17 | 2705, 2584 |
| `umbraQueryWait = 0`, `ue3QueryWait = 0`, `otherEyeWedge = 2` | 6.17, 6.13 | 8.77, 8.91 | 2910, 2816 |
| `scale set CompositeDynamicLights True` + `DetailMode 1` | 5.69, 5.93 | 7.69, 7.69 | 2596, 2658 |
| all of the above | 5.38, 5.26 | 7.74, 6.93 | 2386, 2411 |

The round-1 probes of the paused run that preceded the other session's build, and its uncapped second round (internally
consistent), agree. Nothing else moved the render thread beyond base's spread: `DynamicLights False`, `SpeedTreeLeaves
False`, `DynamicDecals`/`UnbatchedDecals False`, `Distortion`/`LensFlares False`, `FoliageDrawRadiusMultiplier 0.5`,
`SkeletalMeshLODBias 1`, the query waits at 0, `otherEyeWedge = 2`, `pCoresOnly = 1`, `earlyFrameWait = 0` (the late wait:
its GPU span halved, its render work did not change). The all-levers line is about 15% (0.9 ms median, 1.3 ms p90),
mostly by fewer draws; every part of it but the wedge changes what is drawn.

The picture check was too coarse to judge these: `perf-picture-diff.py`'s 10% cells, a still view 35 degrees right that
faced a glass wall, and a view that drifted between the first two snapshots and the rest (the closing base differed from
the opening one in 70/102 cells). Against the closing base: `minScreenRadiusPx` 16 and 8 and `DynamicLights False` changed
no cell, `DetailMode 1` one. A busier view and a finer diff are needed before any of them is offered.

**Where the render thread's time goes** (`sample-render-thread.ps1 -Seconds 20` at base, 11,038 samples over 11.1 ms frames;
our frames resolved with the host's PDB by `resolve-native-symbols.py`, grouped by which of our functions is on the stack):

| Part | Share of the samples | Of which our host's own code |
|---|---|---|
| the first eye: the engine's scene render (under `RenderLevers` `SceneRenderHook`) | 57.5% | 9.0% (the recorder's hooks and Halcyon's draw hooks) |
| the second eye: `draw_replay::Replay` | 17.9% | 6.2% |
| Present: the XR frame, copies, quads | 14.3% (mostly runtime waits) | 1.4% |
| the engine with no host frame (waiting for the game thread, held to 90 Hz) | 10.0% | |

Our host's own code is about 17% of the render thread's samples, about 1.8 ms a frame: the largest piece that doesn't change
the picture. Its hottest lines are the recorder's resource set (`Hold`, 2.8%) and stream growth (`Reserve`, 1.2%), and the
replay's own loop (`Issue`, `Replay`, 3.3%). A further 3.7% of the first eye is `VCRUNTIME140` copies (the recorder's).

**Two attempts at that cost** (session `hostfix`, base eight times):
- Halcyon's ME1 logger resolved its folder for every line: three `CreateDirectoryW` and three `GetFileAttributesW` per
  line, mostly on the render thread, at about one line every 16 frames. It now resolves it once and calls
  `OutputDebugStringA` only under a debugger (`src/halcyon/le1/logger.cpp`, `[MEVR]`). Its samples fell from 1.06% to
  0.04%. ME2's logger also opened and closed the file per line; it now keeps it open like ME3's (`src/halcyon/le2/logger.cpp`).
- `Hold` with a multiplicative hash and a 1024-entry cache of this frame's sightings got worse (3.3%): the hash scattered
  the lookups over the 256 KB index and lost the locality `p >> 4` had, and the cache missed too often. Reverted.

Base with the logger fix: 5.84-6.60 (median 6.1), p90 8.0-9.1 (median 8.5): the same as before within the spread. That's
expected for a cost paid only on the frames that log.

**What this says about the owner's 12 ms.** At this spot the fake headset's render thread works 6.2 ms for about 2850 draws,
and fpsVR's CPU frame time (`poses -> submit, wall`) reads 11.0 ms. With the early wait it counts the wait for the game
thread, so it bounds the work rather than measuring it. The owner's own run read 8.3-8.8 ms a render at 3500 draws with
the world moving and the late wait. The game-setting levers above buy at most 15%, so the knife edge is the engine's draw
count, plus our own 1.8 ms. The next real gain is in the recorder and the replay (fewer calls recorded, no per-call hashing,
no copies the replay doesn't read), not in the game's settings.

## Issue 7: a Bigscreen Beyond on SteamVR, and the frame wait on the fake headset (2026-12-06)

**The player's bundle** (GitHub issue 7, 0.5.1 `0347863d77`; the zip from the report relay's private store, kept local):
a Bigscreen Beyond at 90 Hz on SteamVR with Index controllers, an RTX 5090, the Quality mode, DLSS on, a 2048x2124 render.
Head turns judder with DLSS on or off.
- Halcyon's `[PRESENTHZ]` read 73-85 presents a second against 90 Hz, a frame every 12-13.5 ms: SteamVR reprojects the rest.
- The render thread is not what's slow: the first eye's render was 5.5 ms of work in the one 60 s levers window, the second
  eye replayed. The wedge forced about 2 objects a frame visible, with 0 of its own queries not ready.
- `earlyFrameWait = auto` gave the early wait ("not a streamed Meta headset"). The owner found Virtual Desktop better for the
  same machine; VD is a streamed Meta headset, so auto gives it the late wait.
- 638 of that window's 4,648 frames still had two scene renders (one fallback to Halcyon's second Draw, one re-arm).

**The fake headset, early against late.** Session `2026-12-06_17-06-56-waitab` (local), the installed players' build
`0.5.1+7d415f3f0a` (no deploy), John02's save 89 at this note's Presidium spot, a Quest 3's eyes replayed with a full head turn
every 10 s, `[Performance.LE1] earlyFrameWait` 1 and 0 alternating, 10 s probes. The mod's log confirmed each switch within a
second. The first probe was dropped (another session's build was compiling). The players' build has no `mevr fpscap`, so the
"capped" and "uncapped" halves are one condition.

| earlyFrameWait | Probes | Render thread work, median / p90 ms | Poses -> submit, wall, median / p90 ms | GPU span ms | Frame interval ms |
|---|---|---|---|---|---|
| 1 (early, auto here) | 3 | 8.13-8.25 / 9.78-10.0 | 8.49-8.62 / 10.2-10.4 | 22.9-23.2 | 108.7-108.8 |
| 0 (late) | 4 | 8.15-8.44 / 9.84-10.13 | 0.91-0.97 / 2.62-2.78 | 108.4-108.9 | 108.7-109.0 |

**Reading it.**
- The work is the same under both waits.
- The counter SteamVR and fpsVR call the CPU frame time (xrWaitFrame's return to xrEndFrame, the probe's `poses -> submit`)
  is 8.5 ms with the early wait and 0.9 ms with the late one. With the early wait it spans the game's whole render. With the
  late one it spans only the submit. So the fake headset does show that difference. A player's "12 ms CPU frame time" on a
  non-streamed SteamVR headset says which wait is running as much as how heavy the frame is.
- The GPU span under the late wait covers the whole interval: the GPU work starts a period behind (the sequels' finding,
  docs/systems/performance.md).
- **It can't say whether frames are late.** The null driver ran at about 9 frames a second throughout, below even the
  31 fps of gotchas/fake-headset-thirty-fps-gpu-idle-clock. So whether the late wait holds 90 on the Beyond is for a real
  SteamVR headset. That A/B is with the player (`earlyFrameWait=0` against `auto`, a menu report after each).

**Again at the player's eye size** (session `2026-12-06_17-22-25-waitab2`, local, 17:25-17:27). The same script with the null
headset's per-app scale at 133% (a 3256x3320 eye against the player's 3292x3292) and DLSS mode 1 as theirs. Halcyon's render
stayed 1792x1920: setting the active profile's `sfr2ResX/Y` and `expectedResX/Y` to the player's 2194 before the launch did
not move it, so the render is about 0.8x the player's pixels. Both files were put back from copies, hashes checked. This time
the null driver ran near its usual 30 fps.

| earlyFrameWait | Probes | Render thread work, median / p90 ms | Poses -> submit, wall, median / p90 ms | GPU span ms | Frame interval, median / p90 ms |
|---|---|---|---|---|---|
| 1 (early, auto here) | 4 | 6.96-7.16 / 9.05-9.42 | 7.35-7.53 / 9.57-31.3 | 13.4-13.6 | 33.7-34.0 / 34.7-37.9 |
| 0 (late) | 4 | 7.05-7.32 / 9.58-9.65 | 1.01-1.03 / 1.26-1.68 | 48.3-48.6 | 48.4-48.6 / 49.7-50.2 |

- The CPU frame-time counter repeats the first run: about 7.4 ms early, 1.0 ms late, for the same work.
- **Here the late wait was the slower one:** 48.5 ms a frame against 33.8 ms. With the late wait the next frame's work
  waits behind the previous frame's GPU work, instead of overlapping it, and the GPU span grew from 13.5 ms to the whole interval.
- Caveats: the null driver paces at its slow rate, and the GPU likely sat at its idle clock (not logged in this run), which
  makes every GPU frame long and the late wait's serialisation dear. On the player's 5090 at full clocks the GPU's share is
  much smaller. So this says the late wait is not free, not what it does on a real 90 Hz headset.

## Next

0. **The owner's calls** (2026-12-04): `otherEyeWedge = 2` as the default (built in `ab0149b5`, the same picture as 1, about
   30% fewer forced objects); `minScreenRadiusPx` and the two engine settings above once a finer picture check says what
   they cost; one headset check of `earlyFrameWait = 1` (the fake headset can't show the late wait's query spin).
1. **The recorder's and the replay's own cost** (about 1.8 ms a frame at the Presidium, section above): the plan is
   [research/118](118-recorder-rework.md) (counters first, then cheap local cuts, redundant-state elision at record time,
   the replay skipping our own hook layer, and the replay's constants from one D3D11.1 arena; about 0.8-1.2 ms in all).
   The stream already grows without zero-filling (research/37, experiment 9). Keep `p >> 4`'s locality in any new index.
2. The owner's headset (notes/headset-checklist.md section 6): head turns at Chora's Den and on the Normandy with
   `gameplayExactTag` 1, then 0 and back; and `Select-String MEVR-TAGDEPTH` in `%LOCALAPPDATA%\MELEVR\MELEVR_Log.txt` for the
   headset's real split at 90 Hz. If 1 shakes where 0 doesn't, the arm is not the drawn pose in some case the fake headset
   doesn't reach: the log's lines from that session say which.
3. A quiet-machine timing of the hair cache at the club (the game thread against 4.54 ms).
