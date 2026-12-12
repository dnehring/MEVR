<!-- SPDX-License-Identifier: MIT -->
# Cinematic evaluation pilot

Stage 4B of the [director plan](first-person-director-plan.md), 2026-12-12.
This developer tool triages NPC attention. The player, runtime, existing audit,
acceptance criteria and baselines are untouched. No model can authorize a body
turn, gameplay change or acceptance. No training set has been approved.

## Reproduce

Run from the repository root with Python 3. The first three commands are offline.
The latest matching play is selected by first record timestamp. Use a specific
filename fragment and check the reported source. Use `--play 0` for the earliest.
Keep reports and cached responses private.

```powershell
$out = 'scratch/scene-judge'
python -I tools/scene-judge.py --inventory-since 2026-11-28
python -I tools/scene-judge.py --out $out
python -I tools/scene-judge.py --out $out --scene procer_vixen_intro_d_dlg
```

For optional paid calls, supply OPENAI_API_KEY in the process environment or
set MEVR_JUDGE_ENV to the path of a private environment file. Only the key is
read for authentication. The following calls require explicit model selection
and a positive per-invocation budget for any cache miss.

```powershell
python -I tools/scene-judge.py --out $out --model gpt-6-luna --model gpt-6.1-terra --budget-usd 0.04
python -I tools/scene-judge.py --out $out --cascade --scene procer_vixen_intro_d_dlg --budget-usd 0.04
```

Model inputs contain numeric IDs, NPC role, time, relative position in metres,
face angle, target class or anonymous ID, third-party facing and nearest other
actor distance. No source text, identities, absolute map locations, paths, images
or answer labels are included. The Responses API uses structured output and
`store=false`. This does not guarantee zero provider retention. Cache keys hash
the full request. Reusing a directory permits zero-budget replay of identical
requests. A fresh directory makes an independent paid replicate.
No automatic retries. A failure after submission can incur charges.

[Standard API rates](https://developers.openai.com/api/docs/pricing/) used here
are $0.10/$0.50 for Luna and $1/$5 for Terra per million input/output tokens.
The local guard reserves the serialized request byte count plus 1,024 tokens
at 1.25 times input price and 640 output tokens per batch (8,192 including
reasoning tokens for high effort). It accounts for
completed requests using reported token counts with the input premium.
This is an estimate, not a provider billing limit. Check rates before scaling.

## Read the report

The versioned local decision tree is authoritative for this offline evaluation.
It runs before the network step. The report's `decision` is deterministic and
`advisory` records the model cross-check. Older pilot reports used `decision`
for the cross-check and `local` for the rule result. An API error can interrupt
the advisory report. The local decisions file survives.

Each beat covers a stable speaker/listener pair and entry, split at unusable
records, gaps over three seconds, clock reversal or 16 samples. The index is
zero-based. A beat is a measured interval, not proof of the director's intended
dramatic structure. Missing or hidden participants, prone subjects and unreliable
face axes limit coverage. The right and forward coordinates use recorded yaw.
Positions describe pawn origins. Head direction is a proxy for eye contact.

The local decision tree protects another focus, tracks face alignment and
requires repeated player-directed offset over at least five seconds for a
diversion. It abstains on mixed or missing evidence. The models receive up to
eight beats per request, without the tree's answers. Their cited sample ranges
are validated. The timeline joins votes by original beat, with seconds from
the recording. Read `protect` as leave the other focus alone, `aligned` as
compatible with player contact and `diverted` as a possible sustained mismatch.
Review unresolved cases, conflicting votes and unsupported citations.
Cascade uses Luna first and consults Terra on suspected diversions and
disagreements. Joint unknowns stay unresolved. Terra sees only selected beats,
so compare against both explicit models before relying on cascade.

## Pilot evidence

The eight hand-authored controls include a brief glance, a sustained gaze error,
other targets, missing data and a remote subject. The tree matched 8/8 by design.
Luna matched 7/8 and abstained on the sustained error. Terra matched 8/8.
These are development controls, not independent accuracy estimates.

The latest eligible play per scene since November 28 includes mixed builds and
potential canaries. After excluding invalid poses, 45 of 72 scenes yielded
266 beats. The tree assigned 85 aligned, 17 protect, 1 diverted and 163 unknown.
The other 27 scenes had no usable beats. Each needs better evidence before judging.

| Recorded play | Beats | Result |
|---|---:|---|
| ME2 Miranda introduction, Dec 6 10:14 | 15 | Luna agreed with the tree on 11 and Terra on 14. Both models together left seven for review. |
| ME2 Wilson introduction, Dec 5 04:11 | 5 | Cascade left four for review after pose filtering. |
| ME3 opening elevator, Dec 6 06:30 | 16 | Cascade left thirteen for review. |
| ME2 tower contact, Dec 6 05:42 | 10 | Both models and tree flagged beat 6 at 42.5 to 52.5 s. The existing audit flagged the same actor earlier in that play. |

Miranda beats 8 and 12 changed from unknown to aligned when Terra received
the smaller escalation batch. Both had a target switch. The local abstention
kept them in review. Batch context and sampling variability remain confounded.
Across the pilot, 17 successful uncached responses cost an estimated $0.014
including reruns. No game launch or headset review was part of this pilot.

Next, repeat with different batch order, hold out entire scene families and
compare with human labels. Keep uncertain cases separate. Add camera, gesture
and stage-event timing before judging authored intent or ranking adaptations.

## Deterministic replay and high reasoning

The `attention-1` tree checks roles, observation gaps, other targets, missing
measurements and distance before measuring face alignment. It records the first
uninterrupted offset above 35 degrees lasting at least five seconds, even if
contact resumes later. A target switch makes that beat uncertain. A long gap
breaks the measurement. Each decision includes a reason and zero-based sample
range. Unknown is a valid result. It never counts as a pass.

```powershell
python -I tools/scene-judge.py --inventory-since 2026-11-28 --out scratch/tree-a
python -I tools/scene-judge.py --inventory-since 2026-11-28 --out scratch/tree-b
python -I tools/scene-judge.py --out scratch/high-a --model gpt-6-luna --effort high --budget-usd 0.015
```

The first two commands are offline. Compare the manifest filenames. Each hashes
the mapping from the first record of each selected play to a decision file whose
hash includes policy, input digest and results. Identical normalized evidence and
policy give reproducible decisions. Keep the original evidence for replay. The
latest-play selection can change with new captures. On December 12 both passes
matched across 72 selected scenes, 266 beats in 45 scenes and explicit insufficient
evidence in 27. Of the 266, 163 were unknown.

The third command is the paid control run. Add `--scene` for a recording. Use
separate directories for independent calls. The following compares the exact
same input batches with the original Luna cache. Controls are scored against
expected labels. Other rows measure agreement with the local tree only.

| Case | Beats | None | High A | High B | High labels changed |
|---|---:|---:|---:|---:|---:|
| Controls | 8 | 7 | 8 | 8 | 0 |
| Miranda introduction | 15 | 11 | 13 | 12 | 1 |
| Tower contact | 10 | 9 | 6 | 8 | 2 |
| Wilson introduction | 5 | 4 | 5 | 5 | 0 |
| Opening elevator | 16 | 15 | 14 | 14 | 0 |

The 16 fresh calls used 13,980 reasoning tokens and cost an estimated $0.0101.
Miranda beat 0 changed between unknown and protect. Tower beats 1 and 9 changed
between aligned and unknown. The remaining 43 recorded labels agreed across
both high runs. This comparison measures repeatability, not human-rated quality.
Keep the high-effort option for review. A fitted classifier would need independent
labels, with scene families held out for validation.
