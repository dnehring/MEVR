# Dialogue motion on the authored line clock

2026-12-12 · Offline diagnostic for a single tagged actor and transition.
Use a local pose export and version 2 scene trails from the same game.

```powershell
python -I tools/scene_motion.py --poses $poses --entry 2 --tag hench_wilson --out $newFolder $opening $on $off
```

The tool joins the ended scene, conversation, entry export, actor key and
transition clip. It accepts one full-weight normal-speed translation clip.
It rejects ambiguous matches, cuts within the sample window and gaps over
300 ms. The reference pelvis curve is interpolated at recorded times
relative to line onset, without fitting a delay or changing speed.
The JSON and HTML show the recorded head separately. The export has no
corresponding head curve. Vertical speeds are interval averages and depend
on sample spacing. Keep both reports local.

## ME2 introduction, entry 2

Three protected plays with Wilson at his opening mark. For the last two
the runner used the same `-AfterStartYaw 85` after the interaction to bring
Wilson into view. Only the development pose blend setting changed between
those two loads. The exported FC_DeathArmRight transition reached its
fastest pelvis descent at 1.614–1.715 s, about 250 cm/s downward.

| View and blending | Samples | Pose warnings | Mean absolute pelvis error | Fastest descent interval | Downward speed |
|---|---:|---:|---:|---|---:|
| Opening, on | 32 | 2 | 3.47 cm | 1.55–1.68 s | 224 cm/s |
| Turned, on | 31 | 1 | 3.21 cm | 1.55–1.68 s | 165 cm/s |
| Turned, off | 33 | 7 | 1.20 cm | 1.56–1.69 s | 227 cm/s |

The pawn stayed fixed in all three windows. Both turned views show
Wilson upright, descending and on the floor. The snapshots are seconds
apart. The timing supports an authored fall, while a superimposed head
snap remains possible. Lower pelvis error with blending off came with
more warnings in this pair. Keep the baseline and settings unchanged.
Next record contiguous drawn frames and head transforms across the
same interval. Check for a discontinuity between adjacent frames and
repeat across other transitions before considering a general rule.

## ME2 and ME3 cut recovery, 2026-12-12

Two ME2 briefing recordings showed the player move 28.18 m and 22.88 m
away from a conversation partner who stayed behind. In each case no
floor was found at the destination. The log counted one nearby person.
The stance shows an extra within 10 m there, with no visible conversation
partner nearby. The old test counted any visible pawn. In contrast, all
seven matched large-offset move samples from the introduction and four
from the Veetor door had visible cast near the new boundary. These are
post-move samples. They do not reconstruct every pre-move decision.

The 31 m hand error in the briefing came on a subsequent move back to
the seat. Separate the reason to change location from the time taken by
the drawn pose to catch up. The normal fade holds black for 40 ms, then
eases out over the configured duration. The body drive pauses 400 ms.
The host and game clocks start on different events. Neither game tick
timing nor the host's fade-start log proves which frames were visible.

Use one of the following development DLL settings with the protected
runner's `-Setup` in separate sessions. A fresh process starts off.

* `mevr convo cutprobe trace` logs pose and grip distances each tick up
  to 700 ms after a conversation cut. Missing readings use -1.
* `mevr convo cutprobe placement` also leaves the player at the existing
  position when a distant mark lacks a floor, nearby people would
  otherwise support moving, and the known visible cast is still near
  the player and away from that mark. A recent game fade vetoes this
  change. Inspect the destination line for both eligibility and mode.
* `mevr convo cutprobe resume` independently allows drive during the dip
  once the head returns within the existing 3D recovery threshold. It
  preserves the ordinary hide timers and excludes seated, detached and
  hidden states. Compare with trace on the same actual cut.
* `mevr convo cutprobe off` disables both experiments and the trace.

Run `python -I tools/scene_cut.py $savedLog --out $newJson` on a single
process log. Compare sample spacing, time of the last offset over 2 m,
the first drive tick and the worst paired grip error during 40–400 ms.
The tool refuses empty traces. Retain unmatched cuts and missing hands
as unresolved.

The entry 16 repeat found no supporting people at a 33.51 m mark. The
placement run found none at 34.64 m with the cast local. Both stayed
under the existing rule. Entry 17 and the Investigate probe also had no
cuts. The first entry 17 run overlapped a build during startup. No timing
claim uses that run. All four loads passed the save checks. The placement
condition has synthetic coverage only and early drive has no live A/B.
Next reproduce the nearby-extra condition and compare a real supported
move with trace and resume, including consecutive frames through the fade.

Opening gaze still missed in the no-cut main-wheel runs. The entry 17
log shows a rank 100 look, a refusal at rank 99999 as the reply began,
a successful retry and an authored takeover. Opening drift precedes
that refusal. Do not raise the mod's priority to address either issue.
