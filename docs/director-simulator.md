<!-- SPDX-License-Identifier: MIT -->
# Offline director simulator

## Observe original staging and first-person staging separately

In a protected development session on LE2 or LE3, on foot before the
interaction, select `mevr convo world off` then `mevr convo observe cinema`.
For the second take, use a fresh session, `world on` and `observe world`.
Use the same save, approach and replies. Stop with `mevr convo observe off`
before restoring the world override. The observer never starts the scene,
picks a reply or writes actor state. It records one conversation at tick
entry, before the current frame's world correction. The host, fake headset
and cinema renderer still run. Cinema measures original dialogue staging
inside MEVR, without claiming a stock executable-only run.

For natural A or trigger routes add `-Observe cinema` or `-Observe world`
to a single `scene-reach.ps1` play with `-NoFallback -LineSeconds 0`.
The driver can answer wheels. It omits in-dialogue stick tests and skips.
An observed start is separate from normal coverage. Check the reply log
and fixture receipt independently of the entry sequence.

```powershell
python -I tools/scene_observer.py $cinemaLog --out cinema.json
python -I tools/scene_observer.py $worldLog --out world.json
python -I tools/scene_observer.py $cinemaLog --world $worldLog --out pair.json --view pair.html
```

Use the archived mod logs. Keep them and all generated files private.
One sample per 100 ms or entry change, up to 6000 samples. A window
end is a prefix. Missing ends, lost frames, mode contamination and world
captures without actual holds fail extraction. The trail view uses seconds
relative to the final sample. Raw frames retain elapsed milliseconds,
world pawn XYZ and head positions in rounded cm, yaw in degrees, component
pelvis and head, actor IDs, dialogue roles, NPC look data and the game
camera cache with UE rotator units. Missing bones are null. The camera
cache is not the headset pose. Pairing compares matching entry occurrences
by elapsed time within 100 ms, using unique actor tags and 3D pawn gaps.
Review unequal tails and unmatched actors separately. A gap measures
displacement between modes. It does not establish whether an intervention
improved composition. Peak gaps can reflect one sample straddling a cut.
The report includes head distances for available, non-hidden pairs and
brackets existing opening, squad, circle and restaging log lines with
adjacent sample times. This is partial diagnostic coverage. The display
uses the preceding sample time for each log line.

Use `compile --baseline --calibrate cinema.json` to require cinema provenance.
Replay scoring rejects the calibration capture itself and mixed modes.
Cinema replay takes the recorded opening, applies authored marks including
Shepard's, and bypasses MEVR attention and staging. No custom paths or
replacement casts in that mode. The paired HTML shows actual pawn samples
on a shared scale. Scrub within an entry to compare the same elapsed time.
Older v2 trails stay in a separate legacy group. The observer log reader
supports all three games. The live recorder currently covers the sequels.

## Predict the first formation

Use fresh world captures with the on-foot snapshot and a separate cinema
recording of the same route. Extract both as above. The predictor uses
the last on-foot pawn, view and roster, one original cinema frame and
the exported conversation graph. Only scoring reads the world frames
and AI commands. No network, LLM or saved per-scene destinations.

```powershell
python -I tools/scene_formation.py --cinema cinema.json --world world.json --poses $poses --placement-ms 2000 --speed-cm-s 45 --stop-cm 85 --clearance-cm 68 --out forecast.json
python -I tools/scene_observer.py $cinemaLog --world $worldLog --formation forecast.json --out comparison.json --view comparison.html
```

The new overlay checks both recording digests. Purple shows the predicted
path and position. The cross is the predicted goal. The log below the
viewer shows the actual command when available. Goal distance is only
reported for a single predicted walk and a single logged command. Multiple
commands need actor binding. An empty roster can mean no active companions
or missing data. Check the live squad log. Missing or hidden cast members
are excluded and unmatched squad tags are reported.

The native predictor applies the sequel restoration gates, counts lines
ahead and invokes the existing formation and circle decisions. Restoration
uses distance to Shepard. Formation uses the on-foot view projected to
standing height as an estimate of the held eyes. The first conversation's
squad delay includes the one-second gathering wait. The model assumes a
visible, mobile cast on level ground without scripted movement or a cut
under a dip. It does not predict late joins, updated headset position,
navigation mesh, other obstacles, retries or regathering.

The example uses a fixed two-second opening hypothesis for both scenes.
Choose a time inside the first cinema entry. Speed and stopping distance
are explicit experimental inputs. The optional curved path takes the
shorter tangent route around a stationary player, using two nominal 34 cm
pawn radii here. A blocked endpoint gives no curved estimate. All path
keys are seconds from placement followed by XYZ in cm. Scores cover
visible, held samples after the selected time. Compare the restoration-only,
instant goal, straight and curved errors separately. A small settled
error can hide a poor route.

## Compare takes without tuning

Run the forecast above for each supported approach. Repeat `--case` for
each forecast and the world recording used for its starting conditions.
Include an observed early transition with `--short-opening` and its cinema
and world recordings. Supply fresh output names.

```powershell
python -I tools/scene_transfer.py --case forecast.json world.json --case other-forecast.json other-world.json --short-opening short-cinema.json short-world.json --out validation.json --html validation.html
```

The batch rejects changed placement, speed, stop or clearance, mismatched
world digests and repeated world recordings. A shared cinema reference is
allowed. Check save identity, route and entry order separately. Compare the
first requested XY point per AI actor as a multiset at logged precision.
This tests destinations only. Later commands are counted separately.
Use the per-actor peak and last errors to check execution, including the
player and stationary controls. Excursion starts at the first scored sample
and can miss earlier movement. Inspect the paired timeline and walk log for
stalls, resets and later changes of mark. An early entry change remains
visible as unscored even when the game completed the scene.

## Simulate movement events

Use the same cinema export and a raw world log from the same approach.
Supply explicit pawn-class and stage-name bindings to the tags in the
observer. Leave out bindings for actors with no commands. Compare takes
in a private, standalone error plot.

```powershell
python -I tools/scene_events.py --cinema cinema.json --world-log $worldLog --poses $poses --bind PawnClass actor_tag --bind StageName actor_tag --out take.json
python -I tools/scene_events.py review take.json another.json --html events.html
```

**Forecast.** Only the on-foot snapshot from the world log reaches the
forecast. It uses the original cinema cast and conversation graph. The
walk-in boundary follows the mark while the stationary pawn and eyes
remain on foot. A cut moves the pawn. The first entry supplies the last
sample at or before 2 s. When the entry changes earlier, the last sample
of the opening is also the start of scoring. This separate experiment
leaves the original frozen transfer benchmark intact.

Later cinema root changes stand in for stage requests. For the player,
check one second of rest within 25 cm and changes over 150 cm using the
sequel scene-place rule. The timer can expire between samples. The report
records when the later sample confirmed it. Evaluate later placement and
cast restaging with the native director under two assumptions, clear or
blocked throughout. Both assume floor and immediate placement for accepted
stage moves. A real scene can mix both, with trigger edges, unseen walls,
delays and dropped requests. Neither branch is selected by outcome.

**Command replay.** This diagnostic substitutes observed walk requests,
retries, arrivals, stalls and placement messages. Times use the midpoint
between adjacent observer samples. Placement uses the last matching
cinema mark by the end of that interval. Missing bindings suppress replay.
Check raw logs for unsupported messages and ambiguous actor names. A retry
continues toward the same goal. A terminal event freezes the simulated
position, even for an arrival. A new walk starts from there. A placement
cancels a walk. No measured world endpoint is substituted. This does not
predict when the AI will stall.

Compare the traces on each take's elapsed clock, with matching entry
order and visible held samples only. Both modes use straight movement
at 45 cm/s stopping 85 cm short. The earlier 68 cm detour experiment is
separate. Unmodeled actors, changes of visibility, clock drift, unmatched
AI outcomes and missing geometry limit interpretation. XY agreement alone
cannot establish correct animation, facing or headset comfort.

## Use offline geometry

Use the existing read-only [conversation scanner](../tools/conversation-scan/README.md)
and Python with NumPy. Set `$cooked` to the game's CookedPCConsole,
`$scanner` to the private scanner build, `$poses` to the pose census and
`$worldLog` to the archived log. Work with fresh private output paths.
This example uses the Normandy pair exported under scratch.

```powershell
python -I tools/scene_geometry.py --cinema scratch/cinema.json --world scratch/world.json --cooked $cooked --packages "Bio[APD]_Nor.pcc" "Bio[APD]_Nor_2*.pcc" --margin-cm 1300 --out scratch/region.json
& $scanner $cooked scratch/region.jsonl.gz --geometry scratch/region.json --game LE2
python -I tools/scene_events.py --cinema scratch/cinema.json --world-log $worldLog --poses $poses --geometry scratch/region.jsonl.gz --out scratch/with-geometry.json
python -I tools/scene_events.py review scratch/with-geometry.json --baseline scratch/take.json --html scratch/geometry.html
python -I tests/SceneGeometryTests.py
```

Use the appropriate level family for each case (for example,
`Bio[APD]_ProFre*.pcc` for Freedom's Progress). Include walk and stage
name bindings as above when replaying commands. The optional baseline
is a prior no-geometry event report for the same recordings. The reviewer
checks digests, frozen inputs, actor sets and scored sample times.

The bounds use the original cast and pre-dialogue roster, never the later
world positions. The example margin is extraction padding. Enlarge it if
a query leaves the box. An empty mesh set, wrong game, incomplete scan
or out-of-bounds trace fails instead of silently assuming clear space.
Inspect omitted components and hull counts before reading a miss as clear.

* Opening sight uses the sequels' three InSight segments. From pawn and
  mark heights plus 64 cm, try the direct line, raise the target 80 cm,
  then also raise the source 60 cm. Any clear segment gives sight.
* Later player marks use a direct head-height obstruction, a vertical
  floor probe, predicted nearby cast and trigger edges. The guard samples
  at most 50 cm apart with a 34 × 34 × 90 cm half-extent. Only volumes
  linked to an authored touch event without an explicit disable count.
  Script state, remaining uses and runtime streaming are unknown.
* Straight walking stops at the earlier of the modeled stop and the
  first static contact of a square 34 cm half-width section 50 cm above
  the pawn centre. The subsequent chest ray starts there. A contact is
  evidence against that straight path, not proof the AI stalls. Native
  placement and StageOnce still decide which requests to accept.

StaticMeshActor and StaticMeshCollectionActor collision triangles and
convex trigger volumes are supported across the three games. Dynamic
doors, other collision primitives, BSP, navigation and loaded sublevel
state are incomplete or absent. Raw mesh traces approximate engine
collision filtering. The event adapter currently applies sequel staging
assumptions. Check LE1 policy and paired recordings before claiming parity.

## Check movement eligibility and clearance

Add `--nearby-scan` with the same game's private plain scan to
`scene_events.py`. If the conversation starts in several packages,
select a known one with `--start-package` (without the extension).
Keep the original geometry report for comparison. This example reuses
the log, geometry and census from the preceding steps.

```powershell
python -I tools/scene_events.py --cinema scratch/cinema.json --world-log $worldLog --poses $poses --geometry scratch/region.jsonl.gz --nearby-scan $scan --out scratch/nearby.json
python -I tools/scene_events.py review scratch/nearby.json --baseline scratch/with-geometry.json --html scratch/nearby.html
```

The scanner estimates up to 24 nearby pawns within 12 m of the owner
in that start package. Match by package and object path. Exclude tags
represented by the opening cast or on-foot squad and the henchman prefix.
Two other pawns can share a tag. They only contribute to the native
authored formation check, with no speaking role or walk target.
Presence, visibility, seating, streaming, live facing and spawned pawns
remain unknown. The option assumes the candidates are present and
standing. Compare both forecasts before acting on a change.

For straight walks entering the stationary player's 68 cm clearance,
the report also compares stopping at contact with a tangent route around
the player. Check the proposed curve against static geometry when supplied.
If the actor starts inside clearance, only the separating route is tested.
A wall encountered first or a later placement limits the comparison.
The event forecast stays independent of the measured errors.

`ifStoppedMs` is a conditional timeout estimate, two seconds after the
simulated contact. Separately, replay resets progress at a logged retry
and measures the time from the last sampled 8 cm displacement to the
terminal event. Sparse or hidden samples can overstate inactivity. These
diagnostics cannot select the winning route or establish why an AI goal
was cleared. The original geometry forecast remains the primary route.

With LE2 geometry, `plan.navigation[tag].ifRetry` also projects the
direct step if MoveToGoal clears early. Use the opening actor, player
and requested destination. Stop at the first static hit, player clearance
or 25 cm arrival tolerance. Decline an approaching initial overlap.
The speed estimate comes from EXIT2 (30 cm/s). On a blocked step start
the two-second timeout at the last full 8 cm of simulated progress.

`actors[tag].conditionalRetry` uses the midpoint of a recorded first
retry bracket as its clock. It does not use the recorded destination,
speed or endpoint. Score visible held samples from that point up to
the next command, terminal event or predicted actor/player relocation.
Positive timing error means late. The switch itself remains unknown
before the run. Keep this result separate from the opening forecast.

Use [first-walk goal support](scene-goal.md) for a separate estimate of
early release from the directed floor graph and static endpoint clearance.
Score it only after the forecast has been saved.

## Checking an apparent gaze miss

Run `python -I tools/scene_gaze.py opening.json tick1.json tick2.json --out private.json`
on chronological stance files from one take. Compare the face direction
to the reported aim and drawn eyes separately. `yawOnlyFloor` is the
minimum angular miss at the current head position and pitch, even with
perfect yaw. Keep the settled and held-pose flags when interpreting it.

For matched observer exports use
`python -I tools/scene_gaze.py cinema.json --world world.json --out pair.json`.
The passive sequel observer records the world-space head axis, look rank
and, during held world frames, the previously drawn eyes. Match by entry
and actor within 100 ms. Compare faceDelta and signed face pitches with
faceToAim and faceToPriorEyes. A head axis cannot measure pupil direction.
Legacy pairs with zero pairedAxes give no evidence of matching gaze.

Add `--view private.html` for a chart. Transfer the cinema head axis
by the change in body yaw and place it at the observed world head.
Compare both directions against the same drawn eye ray. Positive
`gainDeg` means the world head points closer to the player. This assumes
upright bodies and measures alignment, not intended attention. The median
includes transitions. `targetGaps` records a missing target ID bounded
by the same target in a single entry. The ID alone cannot tell whether
the game refused a look. Check the accompanying role log. A controller
may keep reporting an aim during an interruption.

## Check attention to props before scoring eye contact

Rebuild the geometry scan with asset paths. Use matched observer exports
and the same game's pose census. For example, in PowerShell run

```powershell
python -I tools/scene_props.py --cinema cinema.json --world world.json --actor $tag --poses $poses --geometry region.gz --ring-degrees 2 --out props.json
```

The tool joins the actor tag to enabled gesture tracks. The Owner alias
requires matching actor IDs within each recording. Missing or ambiguous
lines remain unknown. Check transition keys before interpreting a starting
pose. A start pose followed by an exit key does not establish continued use.

For each matched head sample the center ray and eight rays on a ring
each report the nearest static collision within 150 cm by default.
`direct` counts center hits. `anyProbe` counts samples where any of
those rays hit that instance. Repeat with narrower angles to check
sensitivity. The ring samples discrete directions, not a solid cone.
Collision geometry omits some visible surfaces and moving objects.
Use the combination of pose, timing and spatial agreement as evidence
for review. A missed ray, a prop name or a low head pitch alone cannot
establish attention. Do not infer pupil direction from a head bone.

## Scope

The first implementation runs selected LE1, LE2 and LE3 dialogue routes
from local package exports. Build `mevr-scene-predict` in build-trilogy.
Keep every input and generated file private. The simulator has no game,
headset, network or model dependency during replay.

## Compile and replay

Use a pose census and the matching conversation scan for the same game.
Use the fully qualified conversation name from the census. Every output
file or replay folder must be new.

```powershell
$scene = 'procer_vixen_intro_d_d.procer_vixen_intro_d_dlg'
python -I tools/scene_sim.py compile --game LE2 --scene $scene --poses $poses --scans $scan --path E0 R0 E1 R1 E2 --out $timeline
python -I tools/scene_sim.py replay $timeline --out $folder
```

Open the generated `index.html` locally. Scrub the line clock, step one
sample, or choose an event or a point on the clip chart. Change player
paths without changing the time. The adjacent `replay.json` holds the
inputs and per-tick results. Existing compiled timelines can be replayed
without the original packages.

Use `E13 R14 E16 R16 E18 R19 E19 R11 E12` or
`E0 R0 E1 R1 E2 R2 E3 R3 E4 R11 E12` for
`procer_vixen_briefing_d_d.procer_vixen_briefing_d_dlg`. The compiler
checks ordered entry/reply adjacency including automatic edges. It cannot
establish plot eligibility or active wheel membership. Use [branch
selection](scene-reach-preflight.md) for those checks. A silent automatic
edge consumes no time. Other choices take an optional synthetic
`--wait 2` seconds each. Line lengths come from package tracks.

* `--paths` takes a JSON object of named paths. Each waypoint contains
  seconds and world X/Y offsets in cm relative to the starting player.
  The sampler interpolates linearly and holds the endpoints. Example
  `{"still":[[0,0,0]],"cross":[[0,0,0],[1.8,0,-270],[4.5,0,-270],[7,0,0]]}`.
  Paths do not test collision, navigation, comfort or whether the game
  would accept the movement.
* `--cast` replaces the entire inferred cast. Start from the timeline's
  `initial` object. Each lowercase actor key has x, y, yaw in degrees,
  and a boolean `free` for body turns. Set `squad` explicitly for a
  confirmed squadmate. The player is required. Without overrides, Node1
  is the player, Node2 the owner and subsequent nodes the speaker list
  in order. These are hypotheses, particularly weak in LE1. Missing
  roles remain unresolved. Default bodies are fixed. The simulator treats
  authored mark and animation keys conservatively, protecting their actor
  for the entire line. Real engine targeting, rank refusals and bone-level
  constraints can differ.
* `--stage-once` uses the shared stage space, restage and facing gates.
  It assumes an unobstructed, fixed opening space. A real move is applied
  instantly. The default comparison follows authored NPC marks. Neither
  mode moves the simulated player to a camera or stage mark. Player marks
  remain events. The player follows the selected input path.
* `--hz` defaults to 30. Native replay uses the same role, glance,
  attention dwell and fallback turn functions as the game. Identifiers
  for staggered bystander glances are deterministic offline ordinals.
  State resets between paths. Commands are predicted decisions, not
  measurements of a rendered face.
* Simple full-weight, native-rate transition clips with unambiguous
  translation data supply pelvis height relative to the mesh. Other
  gestures and starting poses remain instructions. The chart never
  interpolates gaps between clips. Keys outside the line are retained
  for inspection and excluded from execution. Full skeletal blending,
  scripted events, dynamic animation selection, IK and rendering remain
  outside this model.

## Calibration and validation

Keep the original timeline. Compile a second with `--calibrate $trailA
--alias owner procer_vixen`. This uses first recorded pawn samples within
150 ms of the first entry and replaces timing only between consecutive
entries linked by a silent automatic reply. It never scales animation time.
Replay each timeline with `--trail $trailB --trail $trailC --alias owner
procer_vixen`. Comparisons require the same game, conversation, ordered
entry sequence and unambiguous actor tags. Repeated calibration files
are refused by hash. Check that different files really are separate plays.
Position errors compare sampled XY at the same time within each line.
Timing drift uses the first observed entry as zero. Trail timestamps can
start after the actual line onset.

To capture **placement decisions** in an already protected development
sequel run, use `-Setup 'mevr convo cutprobe trace'`. The log records
the inputs before StepScenePlace chooses a destination. This is the
rested placement request only. It does not include every raw engine call.

```powershell
python -I tools/scene_sim.py placements $savedLog --vary --out $newFile
```

The original request is evaluated through DecideOpening and the experimental
KeepLocalCast gate. Six optional alternatives each vary one field. They
are sensitivity checks and may be physically impossible combinations.

## First measurements, 2026-12-12

* One protected briefing capture at entry 16 requested a move of 37.13 m.
  It lacked a floor and had zero nearby people. Live and replay both
  stayed. With only the count changed to one the existing rule cut and
  the experimental rule stayed. With only floor support added both cut.
  The live positive case for this guard is still open.
* In two separate introduction recordings, uncalibrated entry 2 started
  1.928 and 1.898 seconds late relative to entry 0. Calibration on a
  third recording reduced those errors to 0.080 and 0.050 seconds.
  The median opening XY error for the owner fell from 119.63 cm to zero.
  This checks repeatability within one route, not unseen conversations.
* With calibrated starting positions, explicit squad membership and
  stage once, Wilson's median entry 0 error fell from 127.29 cm to zero
  in the blend-on comparison. Jacob still had median entry 2 errors
  of 129.93 and 136.73 cm. Next capture actual movement requests and
  distinguish squad follow, navigation and animation travel. Validate
  on a second scene before changing behavior.
* In a synthetic free-owner briefing test, crossing behind and staying
  there produced one turn. A brief crossing, retreat and stationary
  control produced none. These are model outputs. No gaze fix is claimed.
* Cole in LE1 and the Normandy communications scene in LE3 compiled
  and played entry 0. Each had an unbound role. No live parity claim.
* On this machine the median of seven four-path batches at 30 Hz was
  about 114 ms for the calibrated introduction and 205 ms for the
  free-owner briefing. This covers sampling, native process startup,
  decisions and result parsing, excluding compilation and HTML output.
