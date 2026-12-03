<!-- SPDX-License-Identifier: MIT -->
# 110. Walk-ins: people walk to where the scene sends them, never on the spot (2026-12-03)

Status: built on all three games (the sequels' rule in full, ME1's stand and its AI walk's two fixes); measured offline over the
census and in the game on ME2 (section 7) and ME1 (section 8); the feel in the headset is the owner's
(`notes/headset-checklist.md`, "Walk-ins"). Session "First person dialogue fine-tuning" (the dialogue tuning owner).

## 1. The report

The owner, 2026-12-03: "I'll see people who'll do the walking animation but stay in place ... particularly noticeable just with
the Ashley romance scene, where she would enter the room and just kind of stay still at the entrance of it and not walk over to
Shepard." Then: "I'm concerned that they'll walk to a random place instead of where they were headed ... walking speed/slight jog
(if it feels natural?) ... How would we validate this?" and "Build this here. Remember immersion is key and we want to catch all of
these bugs if possible before players encounter them."

## 2. Two causes

1. **The walk-in on the spot** (all three games). A line's gesture can start the body metres off its pawn and walk it back to the
   pawn (the flat game hides the start behind its cut). POSE1's root lock (`ik::inertial::StepRootLock` in `engine/ScenePose`,
   `worldPoseRootLock` 1) pins a pelvis that jumps past 0.3 m to where it stood, so the legs stepped where the person stood until
   the animation arrived. research/103 section 9 counted it; the offline planner (section 6) puts it at **2,157 s on ME2** (1,275
   walk-ins in 228 scenes, median 1.45 s, longest 11.5 s), **3,638 s on ME3** (1,949 in 299 scenes) and 63 locks on ME1.
2. **A placement withheld with no walk to replace it** (ME1, Ashley's culmination `NOR10_09ashley_DS2`). ME1's stage asks a person
   onto a mark (the flat game teleports under a cut); `worldStaySource` withholds the teleport and our AI walk
   (`StartAiWalk` in `game/ConversationWorld.cpp`, the game's `BioSeqAct_MoveToPoint` route) replaces it. The stage's marks are
   **floor points**, half a pawn's height under where a pawn stands (Ashley's: z -36820 under a pawn at -36739). The move action
   adds only 5 units (`vMoveTarget = MoveTarget + 5z`), so `PointReachable` / `FindPathTo` fail and the AI pops its state at once;
   our 2 s stall check then left her at the door ("it stays where it stands"; the 2026-12-03 11:07 run: Ashley's walk started,
   2 s later back in gesture mode, 6.98 m short). Kaidan's mark in the same scene was at his pawn's height and he walked
   (0.25 m from it).

## 3. The rule (core `core/vr/WalkIn`, unit-tested in `tests/WalkInTests.cpp`)

`cw::JudgeLineWalkIn(LineWalkInFacts, LineWalkInLimits) -> LineWalkInVerdict {way, why, walkUnits, wayUnits, ratio, turnDeg}`,
decided once per walk-in, 0.3 s at most after its start (before then a pose that doesn't walk is the root lock's as before):

| way | when | what the player sees |
|---|---|---|
| **Carry** | the scene sends the person to a mark (section 4) at least 0.5 m off, the way from where it stands to the mark is 0.6 to 1.6 times the animation's walk (`worldWalkInRatioMin`/`Max`), no wall between (`BlockerBetween` at 50 units up), the way doesn't pass the player (`cw::WalkPassesPlayer` with the drawn eyes, 50 units clear at least) | the walk plays in place under the lock while the pawn is moved from its place to the mark in step with the walk's progress (`cw::WalkProgress`): turned onto the way over its first 15%, the scene's facing over its last 25% (`cw::CarryPlace`, `cw::CarryYaw`); the walk's own speed, so its own gait (a walk or a jog as animated) |
| **Authored** | the person and the walk's start (its foot and 80 units up) are both out of the player's sight (`worldWalkInAuthored` 1) | the lock released: the walk plays as made, from its start to the pawn |
| **Stand** | everything else (no mark: the walk ends where the person already stands; the mark much nearer or farther than the walk; a wall; the player on the way; not a pawn) | held still where it stands (no legs stepping) until the walk arrives, then blended; becomes Authored once both are out of sight (`cw::StandBecomesAuthored`) |

`why` says which test decided (`Mark`, `NoMark`, `Unseen`, `NotPawn`, `Blocked`, `PastPlayer`, `WayShort`, `WayLong`, `NoCarry`,
`Off`). A carry never goes somewhere the scene didn't send the person: with no mark there is no carry.

The ratio window is the immersion guard: a carry at 0.6 to 1.6 reads as the walk's own pace (0.6 is a slow walk animated for a
longer way, 1.6 a walk stretched into a brisk one). Past it the legs would visibly slide or stride in place; those stand.

## 4. The mark: where the scene sends the person

Sequels (`WalkInMark` in `game/SequelContinuity.inc`): stage once's pending place (`pm.pendingPlace`, a real re-stage withheld for
later), else stage once's `pm.stageAt` when it is more than 50 units (`markUnits`) from where the person stands; never for the
squad or a person the circle touched (the circle owns them). The scene's facing at the mark is `pm.pendingYaw` when the pending
place is the mark, else `pm.markYaw` (the stage's yaw for that node).

A mark half a pawn's height under the pawn's place (0.5 to 1.6 half-heights below, `gPawnCylinder` / the cylinder's height, 90
units if unknown) is a floor point: the carry lifts it to a pawn's height (the same fix as ME1's in section 8).

ME1 (`WalkInStep` in `game/ConversationContinuityLe1.inc`): the mark is ME1's own walk's wanted place (`st->walk.Wanted()` while
its phase isn't Idle). ME1 has no carry (`LineWalkInLimits::carry = false`, `why = NoCarry`): its withheld placements are walked by
its AI (section 8), so its walk-ins stand, then play as made out of sight, and the stand lets go when ME1's walk starts walking.

## 5. The engine side (`engine/ScenePose`)

`ScenePose::Request::walkInChoose` (set by both adapters' `ContinuityTick` / `ContinuityPublish` from `WalkInOn()`) makes the
lock's default for a walk-in **Stand** (held still) instead of Lock (on the spot). `ScenePose::Walk(mesh) -> WalkView` gives the
adapter the walk's start and destination in the mesh's space, its progress and whether it still walks; `ScenePose::Choose(mesh,
serial, WalkIn)` sets Lock, Hold, Stand, Release (Authored) or Carry for that walk-in. Its stats: `onSpotS`, `onSpotFootUnits` (the
bug: seconds and centimetres of legs stepping on the spot), `standS`, `carryS`, `walkReleases`.

The sequels' carry (`WalkInStep`, `EndCarry`):

- each tick `p = clamp((progress - p0) / (1 - p0))` (rescaled from the progress at the decision, so the first tick doesn't pop),
  then `PutPersonAt(CarryPlace(from, to, p), CarryYaw(startYaw, wayYaw, endYaw, p))` (SetLocation + SetRotation, `NoteMovedByUs`);
  a refused SetLocation stands it (`refused`);
- the lock lets go when the walk ends: past 85% the rest is glided at 7.5 units a tick to the mark (`finishing`), else the carry
  is cut short and the mark stays the person's pending place (stage once moves it later, out of sight);
- **the arrival check**: when a carry ends, the person's flat distance from the mark the scene gave (`w.mark`, not the lifted
  target) is measured; more than 50 cm logs a warning, `conversation world: walk-in: <who> OFF ITS MARK: arrived N cm from where
  the scene sends it`, and the audit's `walkInMaxArrivalCm` holds the widest.

## 6. Offline (`tools/stage-once-plan.py`, the planner's `walkin_way` / `walkin_ways`, tests in `tests/StageOncePlanTests.py`)

The same rule over the continuity census (no sight test offline; the marks from the stage's nodes):

```
python -I tools/stage-once-plan.py run --game LE2 --census <pose census .jsonl> --scans <scan folder> --out scratch\walkins\le2-walk
# report.txt's last lines: "worldPoseWalkIn walk: N walk-ins judged; stand: no mark N (N s), ...; the legs on the spot 0 s (lock: N s)"
```

(Game data out: keep the output under `scratch\` and never commit it. The census and the scans: research/103 section 0.)

**ME2** (962 scenes shown in the world): 1,275 walk-ins judged; stand: no mark 936 (1,547 s), way long 125 (220 s), past the
player 11, a wall 8, way short 7; carried 81 (165 s, in 49 scenes; the way over the walk median 1.00, 10% 0.87, 90% 1.37; 220 m in
all); unknown 107 (scenes with no stage places). **The legs on the spot: 0 s (lock: 2,157 s).** Among the walk-ins with a mark the
ratio spreads wide: 0.6-1.6 86, 1.6-3.0 62, over 3.0 77: the over-long ones stand, then stage once takes the person to its mark
(out of sight, else walked by the AI after `worldRestageWaitS` 3 s).

The first offline pass counted 131 carries: it took the node of a re-stage stage once **drops** (a similar location, the camera's
cheat) as the walk-in's mark. The game keeps the person in place for those, so its walk ends where it stands ("no mark"); the
Lazarus run showed it (Jacob's 2.49 m walk-in with a re-stage of 1.20 m dropped, section 7), and the planner now does the same
(`walkin_ways`: a dropped re-stage's mark is where the person stands).

Scenes the planner says carry, for a run: `endgm3_epilogue_c` 5, `omgpra_mordin_d` 4 (Mordin, entries 5 and 7, 2.2 m walks to a
2.7 m mark), `twrmwa_grounded_c` 3, `krohub_wrex_d` 3, `twrhub_concierge_d` 2 (entry 2), `procer_vixen_intro_d` 1 (Miranda's 6.48 m
walk-in on entry 5, ratio 0.68: on a reply path the runner's picks don't take).

**ME3**: 1,949 walk-ins, 1,820 unknown (its scans hold no stage nodes, research/103), so ME3's offline table says nothing about
marks; the legs on the spot are 0 s by construction (3,638 s locked). In the game ME3's marks come from stage once's live
placements as on ME2.

## 7. In the game: ME2, Lazarus, `procer_vixen_intro_d` (fake headset)

One stretch, the same scene three times from the `lazarus-100` fixture (`scene-reach.ps1 -Scene procer_vixen_intro_d -Seconds 60`;
the runner's script, the approach stuck 11 m short at the bay's door so the scene began from there, the replies its own pick 0):
`walk`, then `lock`, then `walk` with the canary. Played entries 0, 1, 2, 7, 8, 10 each time.

| pass | walk-ins judged | on the spot | the feet meanwhile | stood | carried |
|---|---|---|---|---|---|
| `walk` | 2: Jacob (entry 7, a 2.49 m walk), Miranda (entry 8, 0.83 m): both out of sight, as made (no mark: stage once had dropped each one's 1.20 m re-stage) | **0.00 s** | 34 cm (a 52 s lock 1.34 m back that never walked) | 0.40 s | 0 |
| `lock` | (not judged) | **3.85 s** | **808 cm** (Jacob 453 cm in 3.42 s, Miranda 321 cm) | 0 | 0 |
| `walk` + canary | the same 2, as made | 0.00 s | 34 cm | 0.41 s | 0 (so the canary had nothing to aim off: the carry's run is below) |

Under `lock` the legs stepped 8 m on the spot in 3.85 s: the owner's report. Under `walk` the same two walk-ins were let go in
0.04 s and 0.07 s (`root locks 1 (... 0.04 s ...)`), played as the game made them while the player couldn't see them.

**The carry is not yet seen in the game.** Miranda's 6.48 m walk-in (entry 5, ratio 0.68, the planner's one carry in this scene) is
on the conversation's second start (entry 4; the starting list is 0, 4, 36, 37, none with a condition, so another start in the
level's script picks it), not on the path the shuttle bay's start takes. A second stretch tried the planner's next carries from the
`open-late` save (`omgpra_mordin_d` entries 5 and 7, `twrhub_concierge_d` entry 2): neither conversation began from that save
(`nothing began in 10 s` after the approach, both its script actions fired). The carry's rule, its place and yaw and the arrival
check are unit-tested (`tests/WalkInTests.cpp`); the canary (`mevr convo walkin canary on`) is built and unexercised. A save at one
of the section 6 scenes (or Lazarus's second start) closes it.

## 8. ME1: Ashley's culmination (fake headset)

`tools/fake-headset-session.ps1 -Tag ashley-walk3` from the culmination's save (`NOR10_09ashley_DS2`, Ashley `BioPawn_1`, the
conversation's owner), `[Cinematics] worldWalkLog = 1`, the first reply picked, her place sampled every 2 s.

Run 3 (12:03, with the walk-in rule, the lifted mark and the engine's walking):

- Her line's own walk-in (a 2.09 m walk toward a mark 6.93 m off, ratio 3.32): out of the player's sight, played as made.
- The stage's mark for her (withheld): `the game's AI is given it 88 units up`, then the move state still went `InitState`,
  `CanUseStack`, `LeaderCanITeleport`, `HandleTeleport`, `PopState` in the same millisecond (the call trace): the lift was not
  enough. `PointReachable` and `FindPathTo` are natives (not in the trace), so which one refused is not seen.
- The engine's walking took over after 1 s (`the engine's walking takes the rest, 6.98 m`): 130 u/s on a straight line for 1.26 m,
  then 7 to 14 u/s from (-6118, 13107): she walked into something a pawn's cylinder meets and a line at 30 units up does not
  (`BlockerBetween` had said clear). 0.75 s later `it stays here`, 5.7 m short of her mark, until the sampling ended (+16 s).
- The same scene's other walk (`BioPawn_7`, 5.80 m, its mark at its pawn's height) arrived by the AI 0.25 m from its mark.

The likely obstacle was a BlockingVolume (UE3's default blocks a non-zero extent, never a zero-extent line) or something solid within
a person's width of the line; run 4 named it, a static mesh. What followed (built after run 3):

- `AiFallBack` asks with a box nearly the pawn's width (`BlockerBetween(..., extent)`, 0.9 of the radius, half the half height) at
  the pawn's centre: a way a person can't take is not walked (`... stands in a person's way (N m on): not walked`).
- A stage's mark no walk could make (the AI refused and the engine's walking can't or stalls) is **taken once the person is out of
  the player's sight** (`KeepForUnseen` / `TakeUnseenMark`, gated by `worldRestageMoves`, the owner included, never the squad's,
  a circle's or a seat's place): `convo: walk: <who> put on its mark N m away once out of the player's sight: its walk couldn't be
  made`. Never a move in view: a player who keeps watching her sees her stay at the door until he looks away.
- The sequels' carry asks with the same box (its `SetLocation` steps don't sweep, so a line's "clear" could carry a person through a
  volume).

Run 4 (12:15, with these; `build-mono` deployed by the session):

- The same walk-in verdict (2.09 m walk, the mark 6.93 m off: out of sight, as made); the AI refused as before.
- `the game's AI didn't set off in its first second; StaticMeshActor_7 stands in a person's way (1.31 m on): not walked`: the box
  found what run 3's walk stalled on (1.26 m in), a static mesh within her width of the line, which the line at 30 units missed.
- `BioPawn_1's mark 6.98 m away is taken once it is out of the player's sight`, and in the same tick (she was out of sight, the
  fake headset's eyes on the cabin's wall) `put on its mark 6.98 m away`; sampled at +4 to +16 s at (-5964, 12561, -36739), her
  mark at a pawn's height. The end line: `1 marks no walk could make put on out of the player's sight`.
- `BioPawn_7` arrived by the AI 0.24 m from its mark, as in run 3.

So ME1's Ashley is no longer left at the door: she reaches Shepard, by a walk where a person can get through and out of sight where
not. Not seen: a player who keeps her in view the whole time sees her stay at the door until he looks away (the headset's line).

## 9. Settings, console, logs

- `[Cinematics] worldPoseWalkIn = walk` (default on all three games since 2026-12-03, the owner's "realistic walks"), `lock`
  (POSE1's: on the spot), `hold` (STAGE1's A/B: still at most 2 s, then blended); `worldWalkInRatioMin` 0.6,
  `worldWalkInRatioMax` 1.6, `worldWalkInAuthored` 1. Read only while a conversation is held in the world; off with the root lock
  or the pose blend.
- `mevr convo walkin [walk|hold|lock|auto]` (the A/B; prints the tally), `mevr convo walkin canary on|off` (sequels: each carry
  aimed 2 m off its mark, so the arrival check must say OFF ITS MARK).
- Logs: per walk-in `conversation world: walk-in: <who> at N s (entry E, shot S): carried|stood|as made ... (why)` (sequels, first
  40 a conversation) and `convo: walk-in: ...` (ME1); at a conversation's end `conversation world: walk-ins: conversation N: ...`
  / `convo: walk-ins: conversation N: ...` (the tally, the seconds on the spot, stood and carried, the widest arrival).
- The audit's fields (`ContinuityAuditFields`): `walkInMode`, `walkIns`, `walkInsCarried`, `walkInsArrived`, `walkInsCutShort`,
  `walkInsRefused`, `walkInMaxArrivalCm`, `walkInsStood`, `walkInsAsMade`, `walkInsNoMark`, `walkInsBlocked`,
  `walkInsPastPlayer`, `walkInsWayShort`, `walkInsWayLong`, `walkInOnSpotS`, `walkInOnSpotFootCm`, `walkInStandS`,
  `walkInCarryS`. A scene audit with `walkInOnSpotS` above 0 under `walk`, or `walkInMaxArrivalCm` above 50, is this bug back.

## 10. Not verified, left

- The feel: does a carried walk read as walking there (the feet sliding a little at a ratio away from 1)? Does a stand read as
  natural, or as a person frozen while the line starts? The headset's (checklist line).
- ME3 in the game (no stage nodes offline; its live placements should give marks as ME2's do): a sample (`nor_adams_d`,
  `promar_wrapup_m`, `citsam_esc_decision_m`) is owed.
- ME1 carries nothing: its walk-ins stand. A carry on ME1 needs a mark the adapter doesn't have (its re-stages are AI walks).
- The over-long walk-ins on ME2 (ratio 1.6 to 3, 102 of them): they stand and the re-stage rule moves them later. A carry at a
  faster pace (a jog where the game has one) is the possible next step; the owner asked "if it feels natural", so it needs his eye.
- The quit-time fault, twice during the ME1 runs (`SFXGameModeManager.DisableMode` reading null after PreExit,
  exe+0x12DF33, the console's `exit` with Ashley's scene up: run 2 at 11:14 on the build before this change, run 4 at 12:16:25
  on this one). It is research/36's known teardown fault (6 of 48 sessions since 2026-11-12, all in conversations); our two frames
  on its stack resolve to the host's and Halcyon's pass-through ProcessEvent hooks (`ProcessEventHook.cpp:159`,
  `pchud.cpp:2003`), and no handler or write of ours runs in its second. Not this change; its own investigation is open
  ([gotchas/teardown-disablemode-null-read](../docs/knowledge/gotchas/teardown-disablemode-null-read.md)).
