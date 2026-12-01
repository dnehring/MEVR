---
type: Report
title: "ME2's eye-different culling (black boxes through doorways)"
description: "ME2's meshes culled differently per eye (black boxes and door panels through doorways in the intro): the cause, the fix state and how to resume."
tags: [paused-work, stereo, culling, me2]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# ME2's eye-different culling (black boxes through doorways)

- Session: ME2 intro eye-different shadows / culling (transcript 8c1f4f4a-247a-4fce-8d9e-de07375dc526); Written: 2026-11-30

> **Update, later on 2026-11-30: found and fixed on the fake headset (6c666abc), installed for ME2.** It was never
> culling: the lights' scissor rects are worked out on the CPU's symmetric window and land off each eye's own frustum
> (research/102 section 5d, gotchas/cpu-window-off-the-eyes-frustum). The fix is `[Performance] scissorToEye` (default 1
> on LE2 and LE3). **Left:** the owner's headset check on ME2 (notes/headset-checklist.md), ME3 the same on the fake headset (Shepard's
> cabin, the owner's eye size; its headset check is left), ME2's title sequence flicker in the left eye not looked at, ME1's first eye in mode 2 [verify]. The sections
> below are the state before that and are kept as the record; start from research/102 section 5d.

## Goal
The owner, in the ME2 intro (Lazarus, Biop_Procer): "two different views ... what's dark shadow between left and right eye,
... a weird type of flicker". It turned out to be meshes culled differently per eye: black boxes, and each eye drops the
opposite door panel seen through a doorway, also through steam/mist. Goal: both eyes draw the same meshes on ME2.

## State
All on main, nothing uncommitted, nothing on a branch or worktree.
- a1b4e90d: the second eye's borrowed Umbra answers (`umbraShareResults`) can no longer hide meshes. New
  `src/core/vr/BorrowedUmbraResult.hpp` (`borrowed_umbra::Choose`: a 0 from the first eye becomes the first eye's highest
  result, else `kVisibleFallback`). Used in `src/plugin/RenderLevers.cpp` `GetQueryDataHook`. The levers log line now adds
  "(M answered visible instead of hidden)". Host code. **Installed for ME2** via `tools/play-latest.ps1 -Games LE2` at the time.
- ac3d8754: `research/102-me2-eye-different-culling.md` (the handoff: symptom, how to see it, hypotheses H1-H5, next steps)
  and a line in `notes/headset-checklist.md` section 8.
- c33570fc: `tools/make-look-recording.py` takes `--eye-fovs L,R,U,D,L,R,U,D` and `--ipd M` (a real headset's asymmetric
  eyes on the fake headset, replayed with `replay.ps1 -Fovs`); research/102 section 5a (the first A/B run).
- 6b99f256: research/102 corrects 5a: the save used was past the reported place; report 2's aim ray hit sublevel
  `BioA_ProCer_210`.

## Verified
- a1b4e90d built (build-trilogy, build-mono) and the tests passed; installed for ME2. Whether it removes the owner's black
  boxes is **not** confirmed: the reported mirrored door panels came after it (report from the game's menu, 2026-11-29).
- One fake-headset run (sequel-run, ME2, the Quest 3's eyes via `--eye-fovs -54,40,44,-55,-40,54,44,-55 --ipd 0.0628`,
  still poses and with our menu open) at the owner's late-Lazarus autosave: both eyes drew every mesh. That place was wrong
  (late Lazarus, streaming ProCer_350/310/270), so it says nothing against the bug. The machine was restored (0 differences)
  and the run lock released.

## Not verified / known problems
- The main cause is unfixed and unreproduced: each eye culls different meshes in life-size stereo mode 2 on ME2.
- Hypotheses (research/102 section 4): H1 the engine's own occlusion test (ME2 0x336B20) projects through +0x260 (the
  symmetric ViewProjection) instead of the eye's; H2 Umbra's one camera shared by both passes; H3 `umbraEyeMatrix` wrong on
  ME2; H4 `perEyeViewState` stale history; H5 a residual `umbraShareResults` case.
- Possibly needs real head motion (Umbra's query pipeline runs across consecutive resolves regardless of eye) or Virtual
  Desktop's timing to show up; still poses may never reproduce it.

## To resume
1. Read `research/102-me2-eye-different-culling.md` (all of it, 5a last) and `docs/systems/performance.md` (the levers).
2. Get a save at the place: the owner's save at the misty door, or play on from the Lazarus-start `Save_0001` of the
   owner's current career to sublevel `BioA_ProCer_210` (report 2's door) / the stairs doorway (report 1).
3. Skill `sequel-run`: `prep.ps1`, `launch.ps1`, `load.ps1 -Save <career>\<save>.pcsav`, `tools\game-watch.ps1 -UntilWorld`.
4. A moving Quest 3 pose: `python tools/make-look-recording.py <out> 4 90 --sweep 10 --eye-fovs -54,40,44,-55,-40,54,44,-55 --ipd 0.0628`,
   `tools\replay.ps1 -Path <out> -Loop -Fovs`, then a snapshot burst (`tools\snapshot.ps1`); compare the eyes after aligning
   them (shift ~266-276 px at 1088 wide) and crop what differs beyond parallax.
5. If it reproduces: control first (stereo mode 1 vs 2), then one lever at a time under `[Performance.LE2]` in
   `%LOCALAPPDATA%\MEVR\settings.ini` (re-read every second): `umbraEyeMatrix=0`, `umbraShareResults=0`, `perEyeViewState=0`,
   `ue3QueryWait`. The lever that removes it names the hypothesis.
6. Fix in the shared code per the hypothesis; show ME1 unchanged; update research/102 and the ledger; `finish.ps1` in a finally.
   Closed when a moving pose at the door shows the same meshes in both eyes, and the owner confirms in the headset.

## Waiting on the owner
- Start point for the next run: (a) the owner saves at the misty door from the game's menu (quickest, surest), or (b) an
  agent plays on from `Save_0001` (Lazarus start) to `BioA_ProCer_210` (slower, more credits)?
- Headset check (notes/headset-checklist.md section 8): at the two places, does the culling differ with `umbraEyeMatrix=0`,
  then with `umbraShareResults=0`, under `[Performance.LE2]`?
