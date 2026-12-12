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
