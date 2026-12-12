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

## On-foot setup

The owner approved an on-foot trigger on 2026-12-12. The ME2 development DLL alone accepts
`mevr plot set-int <index> <expected> <new>`. It checks the loaded array bounds, calls the game's
`GetInt`, refuses an unexpected value, calls `SetInt` and reads back. The edit affects live plot state
and can enter an autosave. Use the sequel runner with a backed-up career, the game lock and restoration.
Keep the original load behavior for every player. No scene identifier enters the runtime rules.

1. Private arrival `normandy-on-foot` uses slot 999. Recreate its source in the ME2 beta fixture folder with
   `python -I tools/le2-save.py write IN NEW --int 167=0 --state stream_debrief=0 --state stream_debriefStart=0 --level BioD_Nor_117DebriefStart=0`.
   IN is `normandy-before-debrief.pcsav`, NEW is `normandy-on-foot-v1.pcsav`. Verified the new SHA-256
   equals the original receipt's input hash and plot int 167 reads zero. The original coordinates are intact.
2. With the test world conversation setting enabled, use `load.ps1 -Holder $holder -Game LE2 -Fixture normandy-on-foot`.
   Require the drawn Normandy world, mode 0 and at least three seconds on foot. Check `mevr stream chunks`
   for the start level still hidden and `mevr plot int 167` for 0. Abort on disagreement.
3. Issue `mevr plot set-int 167 0 11`. Only proceed on `mevr plot: verified int 167 = 11 (was 0)`.
   If the game has not already started the scene, issue `mevr stream show BioD_Nor_117DebriefStart on`.
   This tests the level's own trigger [verify]. If it stalls, record the stream state and first entry before
   changing anything. Success requires a first-person opening, line progression and return to mode 0.
4. Read `conversation world: placement:` for the out-of-sight moves. Development DLLs record the pre-move,
   requested and observed pawn positions plus player pin and camera Z even after the rolling window expires.
   Foot clearance and eye images remain separate checks. Restore the career even on failure.

### First protected trial, 2026-12-12

Matching development host and module at `304201c6`, session `20261212-042206-048-LE2-dialogue-onfoot`.
After prep, launch and the verified slot 999 load, the runner used these arguments.

```powershell
tools\le2-halcyon-run\conversation-world.ps1 -Holder $holder -Start plot:normandy-on-foot:BioP_Nor:BioD_Nor_117DebriefStart:167:0:11 -Seconds 82 -Every 8 -LineSeconds 60 -StandEye 1.869 -Hands chest -Tag onfoot -Stances -Replies
```

The drawn world, on-foot checks and descriptor passed. The level was absent before and after
the verified write at 04:23:26.936. At 04:23:28.491 both requested streaming flags changed to 1.
At 04:23:28.615 the mod held the view for a scripted moment. At 04:23:34.652 it found no Shepard
track and returned to cinema. Mode 6 persisted through the last sample. Three sampled stereo pairs
showed the same empty room on screen. No placement hook calls, dialogue stances or return to gameplay.
Finish restored the autosave, removed the staged slot and verified zero differences. The game lock
was released and SteamVR and the fake headset were off.

The original run recorded requested flags only. The runner now queries actual streaming state after
the world check. Before retrying, trace the start event and its dependencies offline, including the
two streaming states in [the older recipe](le2-save-adapter.md). Neither the missing track nor the
empty room establishes the cause. Keep the cinema fallback unchanged.

## Attention across scenes

On 2026-12-12, `python -I tools/scene-attention.py build-mono/Release/mevr-scene-predict.exe --since 2026-11-20`
compared each eligible stance with a hypothetical player target, default thresholds, a fresh glance and
permission to re-face if mobile. The Python judge supplies the addressee fact and independently checks
look obligation and body eligibility. Each row needs eyes, position, head, yaw, role and walking status.
Counts include repeated samples. These are policy checks, not observed fixes or independent training examples.

| Game | Conversations | Samples | Held pair in front | Held pair outside | Free pair |
|---|---:|---:|---:|---:|---:|
| ME1 | 33 | 9,006 | 477 | 81 | 1,932 |
| ME2 | 35 | 24,859 | 2,449 | 2,727 | 3,204 |
| ME3 | 27 | 9,567 | 693 | 1,001 | 0 |

Zero disagreements across 43,432 samples. Pair columns exclude bystanders, remote people, other addressees
and lying poses. All visible ME3 speakers and listeners sampled were stunt actors. A mobile ME3 speaker,
the timing of head movements, and whether the adapter read the intended target require live evidence.
Use `tools/scene-check.ps1 -Since f05f1c4c -Plan` to see the required game sets.

### Census comparison

The first pass over existing ledger inputs reported every evaluated speaker standing, including ME3.
`scene_input` had discarded the owner's class and name before `mark_fixed` ran. The scanner already
supplies the class for direct references. A tag lookup supplies the resolved pawn name. Preserve both
routes, and leave unresolved owners alone. The live actor test still comes from the engine.

The forecast also used 60/25 degrees and lacked the live range gate. It now shares the existing 80/40
defaults and a horizontal range above 20 through 400 cm. At 450 cm a synthetic speaker facing away
changed from turn allowed to body held. This range correction alone changed no saved predictions.

To reproduce, use the same scan, doors and default start settings in both checkouts, with separate
output directories. Compare the JSONL predictions by id, and count owners marked fixed in scenes.jsonl.

```powershell
python -I tools/scene-ledger.py run --game $game --scans "$root\scan" --doors "$root\doors.txt" --exe build-trilogy/Release/mevr-scene-predict.exe --out "build-trilogy/audit-$game"
```

Here `$root` is the game's scene-data folder. With the owner metadata restored, 267 of 599 ME3 inputs
had fixed owners and 251 scenes changed look predictions. Of 299 evaluated ME3 looks, 251 were fixed and
48 standing. ME1 (251 inputs) and ME2 (426) had no prediction changes. Opening, positions and finding
lists were unchanged for all 1,276 inputs. These results improve classification. They do not show a
reduction in observed failures. Shared ledger files were left intact.
