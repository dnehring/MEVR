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
- ME3 in the game (no stage nodes offline; its live placements should give marks as ME2's do): a sample is still owed. Two
  Citadel scenes started on 2026-12-03, but both played on the 3D screen (section 11.2).
- ME1 carries nothing: its walk-ins stand. A carry on ME1 needs a mark the adapter doesn't have (its re-stages are AI walks).
- ~~A slow-starting walk steps on the spot until it is judged~~ (section 11.4: Miranda's E5, 0.60 s): fixed by one general rule,
  the on-the-spot guard (section 12), not by a change to the 3% wait.
- No canary for `walk-in-off-mark` until a scene that carries in the game is in a set (section 11.4).
- The over-long walk-ins on ME2 (ratio 1.6 to 3, 102 of them): they stand and the re-stage rule moves them later. A carry at a
  faster pace (a jog where the game has one) is the possible next step; the owner asked "if it feels natural", so it needs his eye.
- The quit-time fault, twice during the ME1 runs (`SFXGameModeManager.DisableMode` reading null after PreExit,
  exe+0x12DF33, the console's `exit` with Ashley's scene up: run 2 at 11:14 on the build before this change, run 4 at 12:16:25
  on this one). It is research/36's known teardown fault (6 of 48 sessions since 2026-11-12, all in conversations); our two frames
  on its stack resolve to the host's and Halcyon's pass-through ProcessEvent hooks (`ProcessEventHook.cpp:159`,
  `pchud.cpp:2003`), and no handler or write of ours runs in its second. Not this change; its own investigation is open
  ([gotchas/teardown-disablemode-null-read](../docs/knowledge/gotchas/teardown-disablemode-null-read.md)).

## 11. How a scene flows: `tools/scene-flow.py` and the runner's cover picks (2026-12-03, the owner's ask)

The owner asked for tools that audit how a scene flows, not only how it starts. The carry went unseen in section 7's runs for a
reason the audit tools didn't show: **the runners answered every wheel with its first card**. Lazarus's hub wheel (E8 and E11:
R8, R11, R14, R18) took R8 each time, R8 leads back to the hub through E9-E11, and every run played `E0 E1 E2 E7 E8 E9 E10 E11 E9
E10 E11 E9` until its time ran out. Of the 4 replies the wheel offered, 1 was taken; 8 of the 34 lines reachable from the start
were played. Offline, the same rule plays 300 lines with 9 distinct before it stops. Miranda's carry (E5) is not on that path at
all: only the conversation's second start (E4) reaches it.

What was built:

- `tools/scene-flow.py` (MIT; tests `tests/SceneFlowTests.py`, ctest `mevr-scene-flow`; no game data in either). It reads the
  conversation's graph from the plain scans (entries, replies in the wheel's order, each reply's entries) and the per-line
  predictions of `stage-once-plan.py` (`plan.jsonl`: each line's walk-ins with their verdict, its real re-stages).
  - `graph` prints the graph.
  - `targets --event carry|stand|re-stage` ranks the scenes by whether their predicted lines are reachable from the first start.
  - `plan --scene <key> [--toward E5,E7] --out <file>` writes, for each reply, the fewest lines to a target (its rank) and the
    replies that end the conversation. It also prints the lines a `cover` runner should play, and names each target that is
    reachable only from another start or only through a reply's later entry (a condition).
  - `report --scene <key> --log <LE2MEVR.log> [--plan <file>]` reads, after a run, the scene trails (`%LOCALAPPDATA%\MEVR\
    scene-trails`, the entries as shown) and the log's walk-in and re-stage lines by entry. It prints the lines, the loops, the
    replies offered and never taken, where the run left the plan, and each predicted event judged: `as predicted`,
    `NOT CARRIED`, `out of sight (as made)`, `not reached`, `no walk-in logged`.
- **The runner's picks** (`conversation-walk.ps1 -Picks first|cover -FlowPlan <file>`; `scene-reach.ps1 -Picks cover` by default,
  `-FlowPlans <folder>`). Each wheel's candidates come from `mevr thespian cards`, whose cards carry the reply's index. The runner
  takes the reply it has taken the fewest times in this run, then the plan's rank, then the wheel's order. Once every card has
  been taken, it takes a reply that ends the conversation. `scene-flow.py`'s `choose()` is the same rule, so the plan predicts
  the run.

Offline over ME2: 47 scenes have a predicted carry; in 26 the cover runner reaches every one from the first start; in 21 some are
reachable only from another start or behind a condition (Miranda's among them). On Lazarus the cover rule plays 31 of the 34
lines reachable from E0.

### 11.1 The carry in the game, ME2: still not reached (two stretches, 2026-12-03)

Five scenes whose predicted carries the cover runner reaches from E0 (`targets --event carry` against
`scratch\walkins\le2-walk2\plan.jsonl`): `twrmwa_grounded_c`, `twrhub_tests_intro1_d`, `citasl_interrogate_post_d`,
`citgrl_forger_thug_d`, `omgmwl_daughter03_d`, each by scene-reach's `open-late` arrival (a late save, then `open BioP_X`).
None of the five began.

- **Stretch 1:** every `open` landed on ME2's squad screen (PartySelect, game mode 7), so the player stood frozen and every
  approach read "moved 0 units". The two that read the level's chunks with the screen up said not-streamed.
- **The fix, in scene-reach's arrival (`Reach-OnFoot`):** the screen's own FinalizeParty (`mevr omni party`), B on the loadout
  that follows (CharacterRecord, `mevr omni close`), and the first card at each wheel of a landing conversation (game mode 5),
  until game mode 0 (180 s at most, else `load-failed: not on foot after: open ...`).
- **Stretch 2, with the fix:**
  - The two Tuchanka routes (`BioP_TwrMwA`, `BioP_TwrHub`) reached the squad screen and the loadout. After that came the
    mission's landing conversation (`Landing_Conversation`, on the 3D screen). The runner of that stretch didn't answer it.
    `Reach-OnFoot` answers it now, but that path has not run in the game yet.
  - The Citadel's `citasl_interrogate_post_d` stood on foot and walked 4 m, then stuck at (-1431, 153). Its level
    (`BioD_CitHub_220AsL`) never streamed in, so the start found no sequence object.
  - `BioD_CitHub_430GRL` and `BioD_OmgHub_500DenVIP` were never loaded after the arrival (`not-streamed`).

Of the 10 ME2 scenes scene-reach has started on this machine, only `procer_vixen_intro_d` has a predicted carry, and it sits on
the second start (section 7). So the carry needs one of two things:

- a save at one of the 47 scenes;
- or the second start forced: the game takes the first entry of `m_StartingList` whose condition holds, so a console write of
  that list (or of E0's condition) would play Lazarus's E4. No such verb exists yet.

The carry rule itself, the arrival check and the canary stay unit-tested only (section 7).

### 11.2 ME3's sample: two scenes started, both on the 3D screen (2026-12-03)

Two scenes ran with cover picks, each reached by a Citadel ride (`citadel-ride-1`, `citadel-ride-2`): `citprs_batmil_sadbat_d`
and `citprs_samara_d`. Both began. The presence rules at each opening gave the player no place, so both played on the 3D
screen and no walk-in was judged.

- **The Batarian hacker:**
  - The approach was not stuck, but A found nothing.
  - The start was fired from where Shepard stood (`SFXSeqAct_StartConversation_0`), so the rules said "far from the owner and
    out of its sight".
  - One wheel, three cards (R11, R14, R20); the cover rule took R11.
- **Samara:**
  - The approach stuck; the start began from there.
  - At the opening the scene's only other person was hidden.
  - One wheel with one card (R18).
- **No trails:** a scene on the 3D screen writes no scene trail, so `scene-flow.py report` has no lines to judge for it (it says
  so).

ME3's walk-ins are therefore still unseen in the game. The scenes to sample next are the ones `targets --scans scratch\scn1\le3
--predicted scratch\walkins\le3-walk\plan.jsonl` lists:

- 41 with a predicted carry, for example `citapt_james_m`, `citcas_grunt_m` and `cit004_epilogue_m`;
- 15 with a predicted stand, for example `cithub_doctor_recruit_d` and `citprs_prop_director_d`.

Each needs a route that puts the player inside the presence rules, i.e. near the owner and in its sight when the scene opens.

### 11.3 The audit tools for the flow (2026-12-03, the owner's "build out these tools")

Five tools, each for a gap sections 11.1 and 11.2 found.

1. **A conversation started at a chosen start: `mevr convo startat <conversation name or part> <entry> | off`** (ME2 and ME3,
   `game/SequelConversationWorld`; a test's verb, never in a player's scene).
   - The game plays the first entry of `BioConversation.m_StartingList` whose condition holds. The verb moves the named start to
     the front of that list (the starts before it keep their order) on the one loaded conversation whose full name holds the
     text, and puts the list back as the conversation ends (`ContinuityEnd`'s caller), at `startat off`, or not at all if the
     object is gone by then (a level change: it logs `not put back ... the conversation is gone`).
   - It refuses while a conversation runs, when no loaded conversation or more than one matches, and when the entry is not one of
     the list's starts (it names them).
   - The field has a ReflectCheck row on LE2 and LE3 (`SFXGame.BioConversation.m_StartingList`); every write is journalled
     (`SequelConversationWorld.startat`, `...startat(put back)`).
   - Runners: `conversation-walk.ps1 -StartAt <entry>` (needs `-Expect`; the verb runs before the start loop, `startat off` if
     the scene never began), `scene-reach.ps1 -StartAt <entry>`; the plan for it: `scene-flow.py plan --start <entry>`.
   - A start still has its own condition: a start whose condition fails is skipped as before, so the verb plays the start only
     where the save's plot allows it.
2. **Routes inside the presence rules: `scene-reach.py` / `scene-reach.ps1 -NearScene`.**
   - Each route now says what the presence rules will make of the opening: `ownerM` (Shepard's stand to the scene's people, the
     stage's mark or else the owner) and `presence`: `world`, or `3d-screen? Shepard N m from the owner (over worldAbsentM 15 m:
     the 3D screen unless the owner sees him ...)`. scene-reach.ps1 prints it as `presence at the opening: ...` before the scene.
   - `-NearScene` (`--near-scene` in the planner) walks the player to the scene's people instead of to where the start fires.
     On the Batarian hacker (11.2) the ordinary route stood 57.6 m from the owner (3d-screen?); `-NearScene` stands 1.5 m from it
     (world).
3. **Flow rules in the live audit, with canaries.** `tools/scene_audit.py` judges the records' `motion` block (the walk-ins'
   tally, all three games' records since section 9):
   - `walk-on-spot` (severity 3): someone's legs walked on the spot 0.5 s or more (`walkInOnSpotS`), the owner's report.
   - `walk-in-off-mark` (severity 2): a carried walk-in arrived over 50 cm from its mark (`walkInMaxArrivalCm`).
   - Canary in ME2's set (`tools/conversation-audit-set-le2.json`), rows in `tools/scene-audit-canaries.json`:
     `walkin-on-spot` (`mevr convo walkin lock`: the walks held at their place). `walk-in-off-mark` has none yet: the canary
     built for it (`mevr convo startat procer_vixen_intro_d_dlg 4`, then `mevr convo walkin canary on`) passed blind in the game
     because nothing was carried (11.4), so it was dropped. ME1 has no walk-in scene in its set and carries none; ME3 has no
     walk-in scene held in the world by script yet (the rows say so).
   - Tests: `tests/SceneAuditTests.py` (the two rules, each limit, records without the tally).
4. **ME1's runner picks by cover too: `conversation-from-save.ps1 -Picks first|cover -FlowPlan <file>`** (default `first`, which
   the audit's baselines were recorded with). ME1's `mevr convo pick` takes a wheel location, and a location holds a category,
   not a reply, so a card is taken as the stick takes it (`mevr thespian stick <card>`: SelectConversationEntry on the location
   holding its category). An investigate topic, or any card while the investigate sub-menu is open, goes through `mevr thespian
   pick <card>` (QueueReply: the plot comes out the same, research/70 section 8, but Shepard's reply line is skipped as it
   starts). A wheel with no card taken on two passes falls back to location 0. `scene-flow.py plan` works on ME1's scans too.
5. **The scene line by line: `scene-flow.py timeline --trail <ring file> [--scans <folder>] [--log <log>] [--json [<out>]]`.**
   - Each line shows:
     - its entry, its start on the scene's clock (the log's `at T s`) and its length;
     - the speaker, and at a wheel the reply taken;
     - for each person: the place at the line's start and end, the metres walked, the top speed and any jumps;
     - from the trail: pose jumps, root locks, facing decisions and pose blends;
     - with `--log`: the walk-ins and re-stages, each on the line of the entry its log line names (a walk-in logged a hair
       before its line starts is still that line's).
   - Flags (`!`): a jump over 1 m across a line's start, a walk-in whose body stood over 1 s after it began (a `stand` verdict
     excepted), 3 s with no spoken line.
   - Limit: the trail keeps positions only for its people's last 30 s (lines and absorbed events for the whole scene), so an
     early walk-in's motion is not sampled. The live audit's tally (item 3) covers the whole scene.
   - `report --runner <conversation-walk folder>` is the fallback for a scene with no trail (the 3D screen): it reads the log's
     begin, the no-place reason, the picks and the end, takes the runner's picks from its `steer.txt`, and infers the lines by
     walking the graph through them (a reply with several entries shows `E6|E7`). It takes the runner's `startAt` when there is
     one.
   - On 11.2's Batarian hacker it infers `E0 ... E12 [R11, card 0] E13 E14 E19 (the end)`.
   - Tests: `tests/SceneFlowTests.py` (synthetic trails and logs).

### 11.4 In the game: start-at and the canaries, ME2 (fake headset, 2026-12-03, 15 min)

One stretch under the run lock:

- **A:** Lazarus (`lazarus-90` fixture, state 100) with `-Before 'mevr convo startat procer_vixen_intro_d_dlg 4'`.
- **B:** the two walk-in canaries.

What happened:

- **`startat` works.** The verb found `procer_vixen_intro_d_D.procer_vixen_intro_d_dlg` (starts `0 4 36 37`) and moved E4 to the
  front. Pressing A played E4, E5, E7, E8, ... (the walk-ins logged at entries 4, 5, 7, 8). As the conversation ended the list
  was put back (`starting list put back (the conversation ended)`). Run B's second canary did the same.
- **Miranda's E5 walk-in is not a carry in the game.** It is a 6.41 m walk. At 24.8 s stage once had asked her onto a node
  4.35 m off and found its node 0.00 m from where she stood, so the walk-in rule judged `no mark: the walk ends where it stands`
  and stood her. All 4 walk-ins of the run were judged so: carried 0, stood 4. The offline prediction (`plan.jsonl`'s carry for
  E5) disagrees with the game, so the prediction must learn this case before E5 can serve as a carry fixture. **[verify]** Which
  input the offline judgement lacks; it looks like the stage's own placement before the line.
- **The new rule found a real on-the-spot walk under the default (`walk`).** `walk-on-spot`: 0.60 s of legs on the spot, the
  feet moving 68 cm meanwhile, at 26.7 s, in both runs that played E5 (A and B's second canary), so it is deterministic. The
  cause is in `SequelContinuity.inc`: a walk-in is judged only once its root has covered 3% of the way
  (`view->progress < 0.03`). From 0.3 s until then, the body is under `WalkIn::Lock` (POSE1's: the root pinned while the pose
  plays). Miranda's walk starts slowly: it was 1.0 s old when it reached 3% (`a 6.41 m walk (1.0 s, 3% in)`), so for about
  0.6 s her legs stepped where she stood. Not fixed here (see section 10).
- **The canaries:**
  - `walkin-on-spot` was caught: 3.83 s on the spot under `lock` (section 7's run measured 3.85 s).
  - `walkin-off-mark` passed **BLIND**: nothing was carried, so aiming carries 2 m off changed nothing. It was dropped from the
    set; the table's LE2 row says why. That rule keeps only its unit test until a scene that carries in the game is in a set.
- **`timeline`** on run A's trail showed the flow from E4 (E4 E5 E7 E8 E9 E10, E8's wheel answered R8). Its first version filed
  Jacob's E7 walk-in (44.1 s) under E5, whose window ends at 44.1 s, and so flagged his root lock as a walk on the spot. Walk-ins
  now go to the line of the entry the log names.

## 12. The on-the-spot guard: one rule for legs that step in place (2026-12-03, the owner's "more general fixes instead of one-offs")

Section 11.4 found Miranda's E5 stepping on the spot for 0.60 s before its walk was judged. Shortening the 3% wait would have fixed
that one case. The same symptom has other causes: a carry that stalls, a stand past its 20 s cap, a lock the adapter leaves
unchosen. So the fix is one rule over the body's motion, below every way: **under the root lock, a body whose animation steps while
it goes nowhere in the world is held still.**

### 12.1 How widespread it was (offline, the pose census)

`guard-census` (scratch; it wraps `tools/pose-census.py`'s `walk_in` and runs the guard's rule over each root lock's pelvis track,
the body still in the world as under `WalkIn::Lock`) measured the walk-ins stepping on the spot between 0.3 s (when the adapters
choose Lock) and the 3% judgement:

| game | locks | walk-ins | on the spot before the judgement | with the guard (0.1 s engage, the pelvis only) |
|---|---|---|---|---|
| LE1 | 424 | 182 | 25 (8.0 s, longest 1.13 s) | 8 (0.6 s, longest 0.10 s) |
| LE2 | 2,622 | 1,063 | 161 (132.9 s, longest 3.60 s) | 71 (5.1 s, longest 0.17 s) |
| LE3 | 3,142 | 1,036 | 218 (167.7 s, longest 4.63 s) | 80 (6.1 s, longest 0.40 s) |

So a slow start like E5's is common (15% to 21% of all walk-ins), not a one-off.

The same run showed that the first rule was too broad. It judged a walk by the pelvis alone (15 units/s), and so it also held many
locks that are no walk-in:

| game | locks that are no walk-in | held | seconds held | longest |
|---|---|---|---|---|
| LE1 | 242 | 87 | 125.5 s of 875.2 s locked | 4.57 s |
| LE2 | 1,559 | 824 | 1,742.1 s of 6,902.5 s | 15.00 s |
| LE3 | 2,106 | 1,135 | 2,497.0 s of 8,699.4 s | 15.17 s |

On LE1 the pelvis moved at a median 30 cm/s while those bodies were held (69 of the 87 under 40 cm/s), against 109 cm/s for the
walk-ins. That speed is a weight shift or a gesture, not a walk. **The feet tell a step from a sway:** a sway moves the pelvis with
both feet planted. The rule now needs a foot to move as well. The census has no foot tracks, so this part is checked in the game
(12.3). **[verify]** How many of the census's no-walk-in holds the foot test leaves; it needs foot tracks in the scanner.

### 12.2 The rule (`core/ik/Inertial`: `StepSpotGuard`, `SpotGuardLimits`; tests `TestSpotGuard` in `tests/InertialTests.cpp`)

Each call, per body, in the animation's component space (before the lock's shift):

1. **It steps**: the pelvis's flat speed is at least `walkUnitsPerS` 15, and a foot (the ankle bones) moved at least
   `stepUnitsPerS` 25 within the last `stepGapS` 0.35 s (a walk's double support between steps keeps it stepping).
2. **It goes nowhere**: the component origin's flat speed in the world, smoothed over `travelTauS` 0.1 s, is under `travelShare`
   0.35 of the walk's smoothed speed. A carry moves the pawn, so it is travel. A move past `teleportUnits` 150 in one call is a
   placement, not travel.
3. **Not counted as a step**: a call where the pelvis or a foot moved more than `jumpUnits` 30 (the line's start pose, the lock's own
   jump, a pop). It leaves the walk as it was.
4. **Held** from the first call that steps in place (`engageS` 0): the pose drawn the call before, so no step is shown.
5. **Let go** when the body travels, when it has not stepped for `settleS` 0.25 s, or when the lock lets go. Then the blend carries it
   into the animation's pose.

`engine/ScenePose` runs the guard for every published body under every way but Release (as made). It is off only for the lock A/B,
`Request::stepOnSpot`, set by both adapters when `worldPoseWalkIn = lock`, so the `walkin-on-spot` canary still sees the legs step.
It holds the face as the hold of Hold and Stand does: the animation's own face bones on the held body. A way that holds (Hold,
Stand) and the guard share one hold. The guard keeps it past the way's end (Stand's 20 s cap, its arrival at 85% while the walk
still steps).

The measure changed with it. "On the spot" (`onSpotS`, the audit's `walkInOnSpotS`) is now the guard's own test: steps in place, not
held. It was the pelvis walking under Lock, which counted a sway as a walk.

Logs:
- `scene pose: <mesh>: the guard held N s (the pelvis N cm/s, a foot at most N cm/s); the walk under the lock N: N% of N cm, <way>,
  still locked|the lock let go`: each hold, the first 20 a body.
- The sequels' pose blend line per person: `on the spot N s, held by the guard N times, N s`.
- The walk-ins' end line (both adapters): `held by the guard N times (N s)`.
- The audit's fields: `walkInGuards`, `walkInGuardS`.

### 12.3 In the game: ME2, Lazarus from E4 (fake headset, 2026-12-03)

Each run: `sequel-conversation-audit.ps1 -Only LE2:procer_vixen_intro_d -Before 'mevr convo startat procer_vixen_intro_d_dlg 4'`.

| build | on the spot (the scene) | the guard's holds |
|---|---|---|
| before (section 11.4) | 0.60 s at 26.7 s (Miranda's E5) | - |
| pelvis only, 0.1 s engage | 0.52 s at 48.0 s; E5's gone | 5 (5.25 s) |
| feet, 0.1 s engage | 0.53 s: Wilson 0.19 s, Jacob 0.19 s, Miranda 0.14 s | Wilson 3 (4.05 s), Jacob 2 (0.31 s), Miranda 1 (0.34 s) |
| feet, at once (the rule above) | **0.00 s** (Wilson, Jacob and Miranda 0.00 s each) | Jacob 2 (0.52 s), Miranda 1 (0.61 s) |

- With the feet test, every hold was a real step: a foot moved at 66 to 286 cm/s.
- Wilson's first hold (0.90 s) was the window before his 0.74 m walk was judged; his later ones were steps in his 53 s lock.
- Miranda's E5 was held at the end of its walk (99%), where the stand had let go and the steps went on.
- The 0.53 s left was the engage time, the first 0.1 s of each hold's step, summed over the scene. Hence `engageS` 0: the foot test
  is the filter against noise, and a false hold costs a still body 0.25 s.
- With the rule above, Miranda's E5 was held 0.61 s at its walk's end (99% of 641 cm, a foot at 153 cm/s), Jacob's E7 0.40 s and
  0.12 s at 97% to 98% of 237 cm; nothing stepped on the spot. Wilson's walk-in was 1.02 m this run and never stepped in place.
- The lock canary (`walkin-on-spot`, the guard off) was caught both times: 3.81 s on the spot with the pelvis-only build, 3.47 s
  with the rule above (the feet 611 cm meanwhile). The feet test still sees the walk the owner reported.
- A second run of the rule above, with the audit's records (`mevr convo stances on`): on the spot 0.00 s, the guard 6 holds (4.68 s
  in all): Miranda's E5 0.61 s at 99% of 641 cm, Wilson 0.61, 0.25 and 2.70 s at 41% to 50% of a 102 cm walk-in that was still
  locked (a foot at 70 to 284 cm/s), Jacob 0.38 and 0.12 s at 97% to 98% of 249 cm. The audit found no `walk-on-spot`.
- That run's audit also flagged "faces off the eyes, median 38 -> 75 deg" (Miranda 75 deg off the eyes at 55.9 s). The guard did not
  cause it; the circle did. The stance records of all four runs show which side of the circle the squad took. Before the guard
  and with the feet at 0.1 s, Wilson stood at y -16807 and Jacob at -16984, and Miranda was 38 deg off. With the pelvis-only
  build and the rule above, the two had swapped (Wilson at -17000, Jacob at -16821), and she was 75 deg off. Her place, her
  yaw and the player's eyes were the same in all four. She turns from Jacob to the player at about 53 s, and at 55.9 s her face
  still lags toward his side. Wilson (89 to 93 deg) and Jacob (36 to 39 deg) moved with the swap. The guard's last hold ended about
  8 s before. The baseline's 38 deg holds only when Wilson takes the north side.

## 13. Faces judged per look, not per record (2026-12-03, the owner's "what would be the more robust solution?")

### 13.1 Why

The audit judged faces by sampling: each stance record (one every 1 to 2 s) caught a head wherever its turn was, and the baseline
compared the samples' median angle off the player's eyes. That median moved with where people stood, not with whether their faces
reached the player. Section 12.3's "faces off the eyes, median 38 -> 75 deg" was Miranda's turn caught at 55.9 s with the squad on
the other side; the same alarm without a fault: the asari scientist's "median 13 -> 20/21/22/23 deg" (research/76 sections 9 and 11,
research/84, research/conversation-exits.md, research/le2-conversations-in-world.md), Miranda's "38 -> 45" (research/69), ME2's
"33 -> 55" (research/96: the circle's AI arrivals vary). A rule that fires on a staging change trains everyone to ignore it.

### 13.2 The rule (`core/vr/ConversationWorld`: `cw::LookAuditSample`, `JudgeLook`, `LookAuditLooks`, `LookAuditJson`; tests
`TestLookAudit` in tests/ConversationWorldTests.cpp)

Every look meant for the player (its game look-at target Shepard or the eyes' stand-in) is followed from its first sample to its
last at the live audit's 10 Hz, on the three games (game/ConversationWorld's `StepAudit`, game/SequelConversationWorld's `AuditStep`),
and judged as a whole:

| Verdict | When |
|---|---|
| settled | within `onDeg` 20 of the eyes for `settleHoldS` 0.2 s |
| slow | settled, but from a start past `offDeg` 35 later than its turn's time |
| drifted | settled, then past 35 for `driftS` 1 s or more |
| off | never settled, and past 35 for 1 s after its turn's time, or never within 35 with under half its turn (`minProgress` 0.5) made |
| near | within 35, never within 20 |
| short | ended within its turn's time, or still turning |

The turn's time: `allowedS = graceS 0.5 + max(0, fromDeg - onDeg) / turnDegPerS 45`. A gap over `gapS` 0.5 between samples ends every
open look; a person missing from a sample ends theirs; at most `maxLooks` 64 a scene (the rest counted as `dropped`). The records
carry the scene's `looks` (`{judged, settled, near, slow, off, drifted, short, dropped, list}`); ME1's summary line too.

The Python rules (tools/scene_audit.py): with `looks` present, `face-off-you` comes from the off and drifted looks (the snapshot
two-records rule is off) and the new `face-slow` (severity 1) from the slow ones; `numbers()` gives `looksJudged`, `looksOff` (off
plus drifted) and `looksSlow`, and `compare()` regresses on more looks off; without `looks` (older records) the median rule stays.
tools/conversation-session.py judges the summary's `looks` the same way. The staging note: each run's staging signature (each
person's bearing from the player's held facing and distance, within 6 m, at the scene's end); a staging-dependent regression
(`STAGING_RULES`) says "(the staging differs from the baseline's: Wilson (84 deg round, 0.3 m))" when someone moved 45 degrees round
or 1 m.

### 13.3 The thresholds, from ME2's plays (the audit set, records since 2026-12-03 17:50)

- Lazarus: Miranda's 106-degree turn settled in 3.8 s (23 deg/s): slow. Jacob's looks end at 37 to 39 degrees (his head turns only so
  far). Wilson stays at 114 to 118 degrees (his authored pose holding the gun): off, the one real fault the per-look rule keeps.
- Tali's turns ran 85 to 116 deg/s; the 45 deg/s of `turnDegPerS` sits between those and Miranda's 23.
- The first judge's noise, fixed before the baseline: Tali from 22 degrees (settled at 0.7 s, allowed 0.54) and a bystander from 13
  were "slow" (now slow only from past 35); Jacob 109 -> 37 degrees in 2.7 s (allowed 2.5) was "off" (now a look still turning is
  short; off needs under half its turn made or a second past 35 after its time).

### 13.4 Baselines

The three audit sets' baselines are written again with the per-look numbers (tools/conversation-audit-baseline.json, -le2.json,
-le3.json: `sequel-conversation-audit.ps1 -Judge <since> -WriteBaseline`, ME1 `conversation-audit.ps1 -Judge <since>
-WriteBaseline`); since research/114 a baseline may merge several plays (`-Plays N`: what any play showed is excused, every play's
staging kept).

### 13.5 A body on the floor has no look (the first two-play baseline, ME2, 2026-12-03 19:00)

ME2's set played twice per scene agreed play for play: every finding in both plays, Wilson's looks 105 and 106 degrees off. Those
were the judge's: Miranda shoots Wilson about 21 s into `procer_vixen_intro_d`; from there his head lies 75 units below his pawn's
origin (Jacob's stands 76 above his), the game still gives the body a look target (Shepard), and three looks "never turned toward
the player" from 105-113 degrees. `scene_audit.lying` (a head more than 30 units below its origin) leaves a body on the floor out
of the look, facing and staging rules (face-off-you, face-slow, look-at-body, speaker-behind, squad-behind, too-close, in-a-line,
speaker-hidden); person-not-drawn still counts it. Miranda's scene keeps one finding, `authored-motion` (Shepard's chest 5 units
against the head, research/76). The ME2 baseline holds no face-off-you since.

Tali's re-introduction (`profre_tali_intro_d#reintroduction`, a stay after the level cutscene) is a real staging gap, kept in the
baseline as minor (staged): nobody moves for the scene's minute; Jacob stands 161 degrees behind the player and Miranda 146 at
1.1-1.3 m, Miranda speaking from there. A walk of the squad into the circle after a moment would change what the player sees: an
owner's question, not a default.
