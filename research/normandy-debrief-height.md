<!-- SPDX-License-Identifier: MIT -->
# Normandy debriefing height, ME2, 2026-12-12

The reported sinking remains open. The earlier 1.90 m estimate mixed two reference points.
In the report build (`b42ed507a1`), `SequelConversationWorld.cpp` logs "held at" from
`gC.held`, the camera before renderer offsets. Its Z is `gC.pin.z + gC.eyeOffset.z`.
Subtracting the companions' pawn Z (91.1) from that camera Z (281) includes the eye offset.
Neither value locates the deck beneath a visible body.

## Reproduce offline

Use the LE2 log attached to report `2026-12-10-203025-LE2` and the end-of-scene ring
record from the same process. The report came later and its rolling sample window lost the positions.

```powershell
$root = Join-Path $env:LOCALAPPDATA MEVR
$log = Get-ChildItem "$root\reports\inbox\2026-12-10-203025-LE2" -Recurse -Filter LE2MEVR.log
Select-String -LiteralPath $log.FullName -Pattern '20:2[67]:.*(put on its mark|eye-height:|walk-eyes-over-drop:|held at \(|kept in the ring)'
$trail = Get-Content "$root\scene-trails\20261210-202740-974-norcr0_debriefing_d.json" -Raw | ConvertFrom-Json
$trail.scenes
$trail.absorbed | Where-Object kind -eq 'root lock' | Select-Object t,who,cm
foreach ($person in $trail.people | Where-Object name -Match 'Miranda|Jacob') {
    $person.name
    $person.rows.Count
    foreach ($i in 0,3,5,7,10) {
        $trail.columns[$i]
        $person.rows | ForEach-Object { $_[$i] } | Measure-Object -Minimum -Maximum
    }
}
```

- Conversation 3 lasted 68.7 s. Add that duration to the ring's relative timestamps.
  The first locks were at about 7.9 and 9.1 s. `StepRootLock` in `core/ik/Inertial.cpp`
  flattens both vectors before subtraction. Its 641 and 608 cm corrections have zero local Z
  and do not write the pawn location. A horizontal displacement can still put feet over different terrain.
- Stage once calls `PutPersonAt` with a full XYZ destination. Both actors moved at 9.1, 15.8
  and 24.8 s, then Miranda at 36.2 and Jacob at 37.7 s. The retained positions start at 38.7 s.
  All 273 rows per person have pawn Z 91.1. No retained pair brackets any of those moves.
- `SequelContinuity.inc` reads `SpaceBases` at camera update. `ScenePose::AfterPose` can write
  the same array after animation evaluation. These are mesh component coordinates (pelvis X
  641.8 and 641.7 cm), without a matching mesh-to-world transform or render frame identifier.
  They cannot establish final world height. The player's own floor checks also failed at 25.1 s
  (eyes 0.63 m high) and 34.2 s (no floor within 3 m). Neither check sampled the companions.

## Next capture

Start on foot before the conversation. Preserve the first 40 seconds across the rolling
window. At each placement record requested and actual pawn XYZ before and after, the player's
pin and held view separately, and the final feet transformed through the matching mesh-to-world
matrix. Trace the floor under each foot on the game thread and keep misses distinct from drops.
Compare the first loss of clearance against placement, pose and camera changes with a stereo
pair at the same instant. Keep the director's marks and poses intact pending that comparison.
