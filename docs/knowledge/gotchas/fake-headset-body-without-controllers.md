---
type: Gotcha
title: On the fake headset with no replayed controllers, Shepard's body is never moved under the view, so a scene run measures a hidden or far body that the player never sees
description: SteamVR's null driver has no controllers. Without a replayed recording, arm IK and the body follower never run, so in a held scene Shepard's drawn head stays where the scene's animation carries it (metres from the eyes), and the head drive's fallback hides his body. A run without hands judged that as a mod bug.
tags: [test-loop, fake-headset, sequels, conversations, body]
status: stable
timestamp: 2026-12-04T14:50:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-04T14:50:00Z }
bitten: [2026-12-04]
---

# Symptom

| where | words |
|---|---|
| the mod's log, a held scene on ME2 or ME3 | `Shepard's drawn head stays 4.33 m from the player's eyes, past what his body can take: his body hidden for the player (the head drive's fallback)` |
| the scene's end | `the player's head drove Shepard's body for 65.3 s (his drawn head at most 5.61 m from the eyes), hidden 4 times for 17.9 s` |
| the conversation summary | `gapOverS` tens of seconds (42.7 s and 44.4 s on ME3's opening walks) |
| the hidden-body trace | `pawn from pin 0.00 m`, but `head from pawn` 0.6 to 5.4 m |

# Cause

The fake headset (`tools/fake-headset.ps1`, SteamVR's null driver) has a head and no controllers. Arm IK's writer and the
body follower run only with tracked controllers. Their status line reads `arm IK writeback: idle (... UpdateSkelPose calls)`
for the whole run. So nothing slides Shepard's body under the view (`BodyAway().on`, no slide limit in a held scene). The scene's
animation moves his mesh's bones metres from his pawn while the pawn stays on the pin, and the head drive's fallback hides him.
In the headset, and with a replay, the same walks hid him 0 times, his head within 0.3 m of the eyes all but 0.1 s
(research/114 section 10.6, the 06:27 and 06:38 runs).

# Check

```powershell
Select-String -Path <the run's LE3MEVR.log or LE2MEVR.log> -Pattern 'arm IK writeback: ' | Select-Object -Last 3
```

If every line says `idle`, the run had no hands: its body numbers (hides, `gapOverS`, head from eyes) say nothing about the player's body.

# Fix

Replay tracked hands for the whole run before judging the body:

```powershell
python tools\make-walk-recording.py <scratch>\hands-stand.mevrrec --plan stand:600 --hands chest
tools\replay.ps1 -Path <scratch>\hands-stand.mevrrec -Loop -Inputs
```

`tools/le2-halcyon-run/conversation-world.ps1` and the `steer-common.ps1` runners already replay hands (`Steer-Hold`). A script
that only drives the console (`mevr convo walk mark`, `pick`) does not. If our menu's first-run guide opens on the first replay,
close it with a replayed B (`tools/owner-calibration.ps1` `Close-FirstRunMenuLe2`).
