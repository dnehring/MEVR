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
Use [selective routing](#selective-routing) for ongoing review. Explicit
`--model` benchmarks intentionally bypass it and evaluate all beats.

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

## Selective routing

The December 12 routing update supersedes the original pilot cascade. Start
with the local pass. Use the private pose census for the scene's package family
and the same game's plain scan directory. The scanner reads installed packages
offline. Use a new output filename for each scan. The example assumes a built
scanner, ME2 BioGame path and private output folder.

```powershell
$scans = Join-Path $env:LOCALAPPDATA 'MEVR/scene-data/LE2/scan'
$poses = Join-Path $out 'ProCer.jsonl'
& $scanner $bioGame $poses --pose-census --game LE2 --only ProCer --threads 4
$sceneArgs = @('--scene','procer_vixen_intro_d_dlg','--poses',$poses,'--scans',$scans,'--out',$out)
python -I tools/scene-judge.py @sceneArgs
python -I tools/scene-judge.py @sceneArgs --sweep-since 2026-11-28
```

The first report shows one play. The sweep is always offline and counts each
play independently. Read the plan before spending. The default cascade
selects nothing. To run an explicit target-switch calibration, use

```powershell
python -I tools/scene-judge.py @sceneArgs --cascade --calibrate-targets --effort high --budget-usd 0.007
```

* Local passes, protected targets and clear findings stay local. Incomplete
  observations go to collection. A role mismatch requires checking the join.
* A focus conflict with repeated usable samples and authored cues in a
  matched entry goes to `calibration_only`. The local decision remains
  unknown regardless of a model vote. Only `--calibrate-targets` selects
  those beats for comparison. An inferred reply cannot trigger a call.
  Optional `--qa-percent N` adds a stable sample of eligible passes and
  protected beats. Its default is zero. Terra requires both calibration and `--escalate` and
  an unknown Luna judgment on a conflict. The models never change the tree.
* One selected beat per request. The cache hashes the model, reasoning level,
  prompt, schema and normalized evidence. Actor IDs are local to the beat
  and the time origin is zero. Only fixed cue categories join the anonymized
  measurements. Private animation names, cameras, stage coordinates and
  graph identifiers remain local. Exact repeats reuse the response. No
  similarity-based reuse. A zero budget rejects an uncached request.

## Director tracks and validation

The local director snapshot joins the full conversation name and entry's
export ID to one line matinee. A named camera switch resolves against the
stage nodes only when a unique geometry is available. The two nearest nodes
to its horizontal axis are candidates. Neither vertical framing, field of
view, camera interpolation nor actual visibility is established. Director
cuts without a simultaneous named switch keep their camera unknown.

Line time and recording time remain separate. A reply retains the preceding
entry index. Infer its track only if a unique direct graph edge reaches the
next observed NPC entry within three seconds. Skips can invalidate this
inference. Do not substitute the preceding entry's animation.

The classifier uses paired animation tags, stage placements, facing keys,
shot changes and interaction roles. Staged motion requires a later placement
and a clip with at least 30 cm of horizontal pelvis excursion for the same
track actor. This whole-clip measurement is a cue, not observed world travel.
Disabled tracks and invalid or zero-weight gesture keys are ignored.
No scene ID selects a policy. Demonstrations, emotional reactions and reveals
require more evidence than a camera cut or gesture alone.

Three package filters (ME2 ProCer and TwrHub, ME3 ProEar) covered 118
conversation records, 2,730 line records and 989 animations without package
failures. Across the four test conversations, 310 of 315 enabled entry
camera keys resolved to stage coordinates. Their 236 matched entry tracks
carried 617 animation keys. Latest recorded plays gave the following.

| Scene | Beats | Entry | Inferred reply | Unresolved | Example classification |
|---|---:|---:|---:|---:|---|
| Miranda introduction | 15 | 12 | 3 | 0 | 5 staged exchanges, 1 staged motion |
| Wilson introduction | 5 | 4 | 1 | 0 | 1 third-party exchange |
| Tower contact | 10 | 7 | 3 | 0 | 4 staged motion |
| Opening elevator | 16 | 10 | 4 | 2 | 3 paired actions |

No consultation was selected on those four plays. Across all 120 recorded
plays since November 28, including repeated tests and possible canaries,
1,420 beats yielded 656 needing evidence, 522 preserved, 239 local passes,
two local findings and one consultation. Miranda accounted for 105 plays.
This measures workload. It does not measure recall or confirm scene quality.

At 27.5 s in the December 6 08:30 Miranda recording, the target stayed
on the player while the other-facing flag cleared. Luna high returned
aligned across samples 0–2. The tree retained unknown. The single request
used 450 input and 81 output tokens, about $0.000097 at the pilot estimate.
Zero-budget replay hit the cache. Deliberately changing one beat in the
synthetic test required only one new request. Next compare selected and
skipped cases with independent labels before expanding the routing policy.

## 2D and world-space evaluation

Run the reference view locally using the scene arguments above. Pose tracks
are optional. Without them, stage cues remain unverified. No predictor
binary, headset, game session or API key is needed. Model flags are rejected.

```powershell
python -I tools/scene-judge.py @sceneArgs --view2d
python -I tools/scene-judge.py @sceneArgs --view2d --horizontal-fov 110
python -I tools/scene-judge.py @sceneArgs --view2d --sweep-since 2026-11-28
```

Open the private .view.html file printed for a single play. The slider
and timeline move by recorded sample, with no interpolation. The stage
menu follows entry, cut, speaker, listener and gaze-target changes. Gaps
over three seconds and timing resets break continuity. A repeated risk
requires two adjacent settled samples in the same stage. The sweep saves
per-play counts and stage summaries in the routes JSON. Treat both HTML
and JSON as private recordings. Use a fresh output folder for a new version.

The reference is a level 16∶9 camera at recorded eye height with the
recorded player yaw and a configurable horizontal field of view, default
90 degrees. Compare the same frame with the player's turn subtracted if
recorded. The map uses forward and right distances in metres. It plots
heads, while nearest distance uses horizontal pawn origins. Head and upper
torso boxes are 20 × 26 and 46 × 54 cm respectively. A nearer box covering
the subject's projected head center indicates possible overlap. Geometry
excludes hidden and prone actors, walls, props and missing heads.

Score the speaker, or the listener on a player reply. Pair coverage also
requires a uniquely identified non-player gaze target. Missing actors,
unsettled samples and remote subjects cannot count as wins. Compare only
the same eligible samples across the three views. Each alternative translates
the entire observer path 40 cm along the opening lateral axis, retaining yaw
and actor tracks. Compare gains, losses and proximity. This is a sensitivity
test. It cannot establish a safe route, an intended camera or a gameplay fix.

Use the discrepancy button to compare the recorded view with inSight.
Both the current LE1 and sequel adapters use a 12 m limit, head orientation,
a narrower view cone and a trace. The report checks range and cone under
the level-camera assumption. Historical builds, pitch, actual tracking and
scenery can differ. Clipped, near-plane, remote, missing and unsettled
samples stay unrated. Agreement is a consistency check only.

## Whole-conversation placement search

Use the same local scene arguments and pose census as above. This search
requires `--view2d` and `--poses`. It runs offline without model access or
a game process. The native per-beat predictor is optional.

```powershell
python -I tools/scene-judge.py @sceneArgs --view2d --optimize
python -I tools/scene-judge.py @sceneArgs --view2d --optimize --sweep-since 2026-11-28
```

The recorded arrangement is the baseline. The grid tests 24 offsets at
20 cm intervals up to 40 cm forward, back and sideways in the opening
view's axes. Every trial translates the observer path or one eligible
subject by a constant world vector. Timing, yaw, heights and relative
motion within each track stay fixed. There is no cut-by-cut repositioning.

* Check role and track ownership across the play. Protect kept formations,
  paired actions, player placement keys and scripted motion. A reply with
  several possible tracks conservatively inherits their restrictions.
  Exclude owners, held actors, changing identities, active walks and
  authored actor motion. Missing geometry can prevent the entire search.
* Compare planar separation at samples and along simultaneous linear paths.
  Reject closer approaches below 95 cm to the observer or 75 cm between
  actors. Already closer pairs must not get closer. These margins are
  offline assumptions. Floor, scenery and navigation remain unverified.
* Reject lost framing of a subject or identified gaze target, a newly
  obstructed subject or a lost owed glance. Credit gains only on settled
  samples. Ignore regained subjects lost to the player's own turn.
  Require consecutive gains in the same stage at the reference field
  of view and at ±10 degrees where valid. Rank by improved stages,
  subject gains, pair gains, smaller shift and then greater clearance.
* The expandable grid identifies the first failing sample where available.
  Rejection counts can overlap. A star identifies the replayable comparison.
  When no option qualifies, the best geometrically promising comparison
  can still be inspected. The report labels it rejected and lists why.
  The JSON `best` remains null in that case. Even an eligible option is a
  lead for investigation only. The result never issues gameplay commands.

### Repeated stage setup

An initial player key is ambiguous. A line and its reply can each repeat
the same setup. In an optimized report expand **Player placement evidence**
to inspect the entry, inferred reply, key class, pawn travel and turn.
`sceneWants` is the last location requested by a withheld placement or
move track. It can persist. Use Shepard's pawn transform to measure what
actually moved. A stationary camera cannot establish this.

Only consider relaxing the observer placement veto when separate tracks
share one zero-time node and yaw, without player action keys. Require a
fresh request followed by the same request, a unique outgoing reply edge
where applicable, a stable boundary and a horizontal request within 5 cm
of it. Check the same pawn from the sample before through the sample
after each occurrence, within 5 cm and 5 degrees. A gap over three seconds,
a cut or a changed or missing request breaks the comparison. Keep actor,
formation, action and clearance checks. The thresholds are exploratory.
The result only admits an offset to offline investigation.

## Character corpus

Use a complete, separate pose export for each game and its plain scan
directory. Supply exact actor tags and recorded aliases. A numeric pawn
instance suffix is optional. Name tokens find leads, never a speaking
role. Radio tags are separate. All output stays local under a new private
directory. The example includes ME1 as a control.

```powershell
$data = Join-Path $env:LOCALAPPDATA 'MEVR/scene-data'
python -I tools/scene_corpus.py --compare-all `
  --source LE1 $le1Poses "$data/LE1/scan" --source LE2 $le2Poses "$data/LE2/scan" `
  --source LE3 $le3Poses "$data/LE3/scan" --tag hench_vixen --tag procer_vixen `
  --tag procer_miranda --tag global_miranda --voice radio_global_miranda `
  --token miranda --token vixen --alias Miranda --alias SFXPawn_Miranda --out $newFolder
```

Filter corpus.html by name, game or evidence. Expand a row for the authored
entry indices, possible repeated keys and observations. Speaker and listener
counts use explicit graph slots or the owner when all known start bindings
agree on the character. A conditional squad line may never run. Head framing
uses the 90-degree reference. Multiple matching actors in one sample remain
ambiguous even if only one is visible. The recorded role cannot be transferred
to a visible double without separate identity evidence.

Use **Matched entries** to measure recording progress. For each game and
conversation, intersect the authored speaking indices with those observed
while a single matching actor was speaking, visible by flag and upright.
Listening on a reply can retain the previous entry index and adds no
speaking coverage. Replays count once per index. Expand a row for covered,
missing and unmatched indices. An unmatched index needs a binding check.
An index match alone does not prove line completion, visibility on screen
or that a branch can be reached during normal play.

**Owner only** is a separate diagnostic for unnamed owners. All scanned
starts must agree on the object name and coordinates. A sample must have
no alias match, one upright, non-hidden owner speaking on an owner entry,
the same object name and a start position within one game unit of the
export (recordings round positions). Never add a generic actor number as
a global alias. Use a curated `--stances` directory to exclude unverified
loads. The corpus cannot infer a successful load from a stance alone.

### Review continuity across plays

In a single `--view2d` timeline, open **Continuity review** and select the
times on a row to see the recorded samples before and at a finding. The
first pose jump has its own recorded time. Later increments of the running
counter lack individual timestamps. A facing cue appears only for a unique
speaker on a matched entry when the recorded jump time equals the sample
time at recording precision. The cue describes the line, and may occur at
a different instant within it. It never clears an audit warning.

For an actor previously in sight, distinguish an explicit hidden flag
from a missing object. An identity gap means that a single matching name
at the exact previous position lost its object ID. This can happen when
the participant list changes to a bystander list. It cannot establish
whether that actor remained visible.

With `--compare-all`, inspect `recurring` in the corpus JSON or expand a
character row for `recurringContinuity`. Groups use game, conversation,
object ID, adjacent entry indices, role and observation type. The same
group must occur in at least two different source plays. Sample indices
are zero-based within the indicated source. Cut changes, dips, sampling
gaps over three seconds and unbounded jump reports cannot establish repeats.
A jump between samples can count when both samples bracket its timestamp
with the same visible object, role and entry. It receives no cue attribution.
These are repeated observations, not independent votes on quality.

Optional `--compare-all` evaluates the optimizer on every recorded non-moment
conversation in the supplied games. The JSON keeps one result per play
including missing joins. Unplayed graphs supply static controls only.
For a timed review, select the source play in the single-scene tool above.

## Offline spatial alternatives

Build the mevr-scene-predict target. Use a private output directory and the
same pose export and scan folder as the director join.

```powershell
python -I tools/scene-judge.py --scene $scene --poses $poses --scans $scans --out $out --spatial build-trilogy/Release/mevr-scene-predict.exe --sweep-since 2026-11-28 --spatial-controls
```

Sweeps never call a model. Omit both sweep flags for one play. In that mode
the spatial report is a separate local file. Only the existing explicit
model options enable model review. Use --cascade with an explicit calibration
or QA selection for selective review. Explicit --model benchmarks every beat.
The original route survives as preSpatialRoute when a native attention
exemption or a local constraint removes a consultation or finding.
World coordinates, cast identities and candidate sites stay local.

For matched entries, speakerWindow filters placements and gestures by
speaker slot, observed ownership and the latest plausible line time.
After an observed entry change within three seconds, elapsed time since
the preceding sample gives an upper estimate assuming normal playback.
A gap invalidates it. Keep unresolved tracks and paired gestures. A cue
can persist after its key because the recording lacks a reliable end time.
Raw line cues remain available separately. Performance protects the actor's
head, body and location while allowing a confirmed displaced gaze target.

faceWindows records inclusive sample indices where the face stayed off
target for five seconds of continuous owed attention. A cut, loss of
attention or unsettled sample breaks the interval. Preserve observed
recovery and retain the raw decision for comparison. Read the route as
attention triage only. A local pass can still have spatial warnings.

Sweep counts group exact initial actor and player coordinates. Distinct
moves additionally require a different endpoint or starting pair. These
counts do not establish independent scene families. offsetBlocked tests
planar sightlines 3.2 cm either side of the recorded view center. This
assumed separation helps find edge cases for matched stereo capture.
It cannot measure rendered visibility, depth, walls or user IPD.

The predictor reads one frame per line in --spatial mode. It uses the
shared mobility, attention, neck, bearing and sidestep functions. Python
groups samples within a beat and ranks eligible alternatives by remaining
issues, then intervention cost. Ties prefer preservation, eye target, head,
body and finally translation. Cinema remains under the presence policy.
Scores describe a forecast over recorded time. They cannot drive a live
actor because later samples are unavailable at the start of a line.

Read constraints and each choice's veto before interpreting preserve.
A held person may glance within reach. An actor facing someone else,
a kept formation, a transition or an unconfirmed track can prevent changes.
The offline estimates allow a second of dwell before turning at 60 degrees/s
and optimistic travel at 1.4 m/s. A provisional site survived planar
clearance, sightline and swept path tests only. Every site still requires
live floor, wall, navigation, animation and both-eye checks.

The optional control copies aligned, entry-matched beats with no recorded
defect and injects a body target displaced 60 cm from the eyes. It leaves
the recorded pose and timing intact. Counts include short and protected
examples. Use these to exercise vetoes, never as human quality labels.
