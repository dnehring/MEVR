---
type: Report
title: "Biotic gestures, their haptics, and Virtual Desktop's haptics probe"
description: "Biotics cast by hand gesture on all three games, each gesture with its own controller haptics, and the Virtual Desktop haptics probe: what landed, what is unverified, how to resume."
tags: [paused-work, powers, biotics, haptics]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# Biotic gestures, their haptics, and Virtual Desktop's haptics probe

- Session: Biotic/tech attack targeting system (its local_ id isn't visible from inside the session; transcript
  32faf7b6-418b-4a70-8726-64b0eb30fb42); Written: 2026-11-30

## Goal

Biotics cast by hand gesture on all three games: one shared core (`core/vr/BioticGestures`, `core/vr/BioticHaptics`) and
thin per-game adapters (`game/PowerWheel` `TickBiotics`). Each gesture has a feel of its own in the controller. The owner on
2026-11-29: "Are we building a robust system that can be applied to all 3 games?" Yes: one core, three adapters. The latest
side question: does Virtual Desktop's runtime carry richer haptics "under the hood" (a black-box probe, no feature request)?

## State

All on main, nothing uncommitted, no branch or worktree of this work open:

- **a0fb20be** Biotics: let go like a ball (the grace, `bioticFocusGraceS` 0.25 s), and a feel of its own for every gesture
  (`core/vr/BioticHaptics`: hum as it builds, snap at the cast, thump on release; research/88 section 13).
- **aab58ab4** Biotics: a gesture with no power spends nothing (`Input::live`, `Step::unassigned`, test `TestUnassigned`);
  ME2's and ME3's Biotic Charge is a target power (`ChargeLike` in `game/PowerWheel`: "No target" without an enemy).
  research/88 section 14, CHANGELOG, a headset checklist line. Fixes the owner's ME2 Vanguard punch report.
- **9e7c63e1** research/105-controller-haptics.md (what each runtime and controller renders beyond OpenXR's core
  vibration; recommended pattern changes; a 10-step PCM path for Link) and `tools/vd-haptics-probe/Main.cpp`
  (CMake target `mevr-vd-haptics-probe`, under `MEVR_BUILD_TESTS`: in `build` and `build-mono`, not in this checkout's
  `build-trilogy`). No game code in this commit.
- Earlier commits of the same line (the fist layer, the shield and bolt rules, the lift/slam direction, the arena's waves):
  research/88 sections 8-12 name them.
- Installed: `tools/play-latest.ps1` put **0.5.0+aab58ab44f** on LE1, LE2 and LE3 on 2026-11-29 (9e7c63e1 changes no ASI).
  Confirm with `tools/mevr-status.ps1 -Has aab58ab4`.
- Local only (gitignored): `scratch/haptics-research/` (the report's raw research notes, four files), `scratch/vd-haptics-probe/`
  (the old copy of the probe and its last `query.txt`).

## Verified

- Offline: build-trilogy built `mevr-tests` and `MEVR-LE2-mod`, ctest 96/96 (aab58ab4), including `TestUnassigned`,
  `TestFeels` and the grace tests.
- The players' build of aab58ab4 built and deployed by play-latest (all five targets).
- The probe builds under /W4 /WX (`build`); its `query` run, with no headset connected: Virtual Desktop's
  `VirtualDesktop.LibOVRRT64_1.dll` loads, all eleven LibOVR calls are exported (the three buffered-haptics ones too),
  `ovr_Initialize` = 0, `ovr_Create` = -1007 (`ovrError_NoHmd`).
- Nothing of a0fb20be or aab58ab4 has been tried in the headset yet.

## Not verified / known problems

1. The owner's ME2 retest of the Vanguard punch after drawing the fist back (aab58ab4). In the log: no "held back ... after a
   fistpull"; with no enemy, "No target" instead of a silent "started". The owner will try it themselves.
2. The grace's 0.25 s, and whether the nine gesture feels can be told apart on a Quest over Virtual Desktop (research/88
   section 13's last paragraph).
3. The probe's real answer: the buffered-haptics descriptor (`SampleRateHz`) and whether frequency changes the feel on VD.
4. Known tradeoff, accepted (research/88 section 14 item 4): the return of an unassigned motion is no longer gated, so an
   open push with nothing on it, then a fast return, can cast an assigned pull.
5. research/105's recommended pattern changes are not made: gaps of 55 ms or more, ticks of 30 ms or more, trembles at
   10-12 Hz gated at depth 0.8 or more, peaks of 0.85 or less, the hum's quiet window at least the pattern's length + 0.1 s,
   and 170 Hz in place of 0 on SteamVR.
6. ME3's loaded saves have no hostile, so the casts there are unproven by `biotics.ps1` (the sequel-run skill's note).

## To resume

1. Read research/88 sections 13 and 14, research/105 (the first section, the per-path table and the last section),
   docs/systems/powers.md (the biotics paragraph), then `src/core/vr/BioticGestures.cpp`, `src/core/vr/BioticHaptics.cpp`
   and `TickBiotics` in `src/game/PowerWheel.cpp`.
2. `tools/mevr-status.ps1 -Has aab58ab4`: is the installed build current?
3. The VD probe. The owner is connected through Virtual Desktop, no game running. Build it if needed
   (`tools/build.ps1 -Tree build -Target @('ZERO_CHECK')`, then `-Target @('mevr-vd-haptics-probe')`). Run
   `build\Release\mevr-vd-haptics-probe.exe query` (Start-Process with a 30 s timeout, output to a file), then `feel` with
   the owner holding the left controller. Ask which of the six narrated steps felt different, then write the answer into
   research/105's last section, which says what each answer means, and delete the headset checklist line.
4. If the owner wants the retune (question 2 below): change the patterns in `core/vr/BioticHaptics.cpp` per research/105's
   table "Gesture | Commit today ...". Keep `TestFeels` passing (open-hand lighter and higher than fist). Build with
   `tools/build.ps1 -Tree build-trilogy -Target @('mevr-tests','MEVR-LE2-mod') -Test`, install with `tools/play-latest.ps1`
   (game closed) and get the owner's verdict once.
5. A PCM path on Meta's Link runtime: research/105's ten steps. It needs the owner's yes and a Link session to check.

## Waiting on the owner

1. **The VD probe run**: connect through Virtual Desktop (no game) for about two minutes: now, or another time?
2. **Retune the biotic haptics to research/105's per-frame values** (wider gaps, slower deeper trembles, lower peaks): yes,
   wait for the probe's answer first, or keep the current patterns?
3. **A Virtual Desktop / VDXR request**: if the probe shows buffered haptics (a rate above 0), draft a request to VDXR's
   maintainer for an `XR_FB_haptic_pcm` mapping, for the owner to post: draft it, or not?
4. **The fist layer's defaults** (research/88 section 7 item 1) and **Singularity on the sequels' lift** (item 2): yes, or
   other assignments?
5. **Restore saves from `%LOCALAPPDATA%\MEVR\arena-backup\2026-11-25_20-59-04`** (taken before the arena runs): restore now,
   or keep the current saves?
