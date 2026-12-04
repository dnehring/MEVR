<!-- SPDX-License-Identifier: MIT -->
# 111. ME1's Chora's Den: high CPU, and microstutter on head turns but not stick turns

Status: measured on the fake headset (2026-12-03); two fixes proposed, neither landed.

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

## Next

1. The owner's headset: any ME1 session with this build, then `Select-String MEVR-TAGDEPTH` in
   `%LOCALAPPDATA%\MELEVR\MELEVR_Log.txt` (the real depth mix at 90 Hz, at a quiet place and at Chora's Den).
2. The two fixes above, each measured the same way (the stacks; `[MEVR-TAGDEPTH]` error 0 with the exact tag).
