---
type: Workstream
title: Cutscenes in first person
description: What ME1's level cutscenes do when first-person scenes are on - the parked Shepard and the clouds (fixed on main), remote shots on the 3D screen (default on main), the footage at half rate, Shepard's authored body hidden, the cutscene census and the treatments offered to the owner (lane CUT1, on a branch, unlanded).
tags: [cutscenes, moments, first-person, 3d-screen, me1]
status: draft
timestamp: 2026-11-22T15:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-22T15:00:00Z }
---

# The owner's reports and words (2026-11-22)

- "the character is actually just transported almost into like the clouds of one of the planets, and we don't actually get to
  see what's happening" (the comm room's transmission, Ashley's introduction).
- "Remote shots should indeed switch to the 3d screen."
- "I'm curious if it's possible that the opening scenes where we're watching the carnage on Eden prime to be viewed in game."
- Ashley's introduction could be "a quasi random encounter where we see her fighting the geth"; scenes like the wall-crawling
  geth "don't provide any narrative value" (candidates to cut).
- "Is there anything we can do with the video footage to have the game play it back at half the frames as the game?"

# What is on main

- **A Shepard parked at the level's origin is never followed** (FPC9, ef2bddda; an ME1 bug): the cutscenes
  `ANIMCUTSCENE_GLO_00_B_Sovereign` and `ANIMCUTSCENE_PRO_10_F_Ashley` park Shepard at (0,0,0) while filming, and the held
  moment took the view there, into the sky.
- **Remote shots on the 3D screen by default** (d90d0d1e, the owner's yes): `[Cinematics] worldRemoteShots = screen | follow`;
  the game's camera over `worldRemoteShotM` (30 m) from the player and Shepard for 0.3 s plays the cutscene on the 3D screen,
  the player's place kept, first person after it; ME1 and the sequels.

# Lane CUT1 (stopped 2026-11-22 by the owner's quota, unlanded)

Branch `worktree-agent-a9497f2d5950789b1` (worktree `.claude/worktrees/agent-a9497f2d5950789b1`), 5 commits on d90d0d1e, the
tree clean, **not built or tested by the coordinator**; its research note is research/85 on the branch.

- e02e486e the census: `tools/cutscene-census.py` over the hands census's records.
- 772c1606 **the footage at half rate** (the owner's request): a remote shot on the 3D screen shows each game frame twice, all
  three games, `[Cinematics] remoteRate = half | full`. Measured on the fake headset: 3,378 presents, 1,689 frames shown,
  1,689 held; the headset's rate unchanged, no pacing hold.
- 1db25c66 two ME1 bugs: **Shepard's authored body is never shown apart from the player** (in the first-person transmission
  his cutscene-animated body stood in the room in front of the player: research/76's rule broken), and **a parked Shepard is
  no walk to wait for** (the walk-along rule had paused the transmission 120 s, "the player is 114.7 m behind Shepard": the
  owner may have seen a two-minute freeze there).
- c6411465 research/85 run A; research/69 item 46 corrected; status row 47.
- 7f0b8ec9 the authored-body rule in the core (`cw::StepAwayBody`, hysteresis unit-tested).

**Findings that change the picture:**
- The comm room's transmission is filmed **in the comm room**: the Eden Prime footage is Bink video (`BioSeqAct_Movie` x4) on
  the room's own view screens, the cutscene's camera 4-7 m from Anderson. FPC9's "403 m" was the camera against the parked
  origin. With the parking fix the remote rule doesn't fire there: **the transmission now plays in first person in the comm
  room, the footage on its screens** (the owner's question answered: yes, in game). Ashley's far shots (57 m) still go to the
  3D screen. main's CHANGELOG line saying the transmission goes to the 3D screen is wrong for ME1; CUT1's branch corrects it.
- **ME1's own skip does nothing to level cutscenes** (`SkipCinematic`; no `BioSeqEvt_CinematicSkipped` in any package).
  CUT1 was about to test a skip of our own (fast-forward through `SeqAct_Interp.PlayRate`, effects kept) on Feros's geth
  introduction and Therum's hopper drop.

**Not done:** the skip tests; the live-encounter study of Ashley's introduction; the in-room window option's cost; the census
tables and the per-kind options for the owner; the final report.

# The treatments to offer the owner per kind of cutscene

The 3D screen (today's for remote shots); a stereo window in the room (scene captures, as the galaxy map's window); skipped
with its effects kept; a live encounter (Ashley). None becomes a default without the owner's choice, except the half rate
(asked for).

# To resume

A lane on the branch with brief `coord/brief-cut1.md`: build both trees, rerun run A's checks (transmission in first person
with no second Shepard and no freeze; half rate), then the skip tests, then the census report and options. Resolve the
research/69 number 47 clash with FPC10 before landing the second.

# Citations

- [research/69](../../../research/69-conversations-everywhere.md) item 46, "A moment in the world"; [research/52](../../../research/52-cine-3d-screen.md); [research/76](../../../research/76-no-authored-shepard.md).
