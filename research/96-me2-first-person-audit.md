<!-- SPDX-License-Identifier: MIT -->
# ME2's first-person scenes, audited as ME1's were; start positions against the drawn scene (lane AUD2, 2026-11-28)

**Why.** The owner, 2026-11-28: "get the sequels to feel as much like me1 for most/all interactions", and of ME2's Miranda scene:
"there are some scenes where we actually have to walk into the room, like when we meet up with Miranda, we actually have to walk
into a space, but when I was testing it manually, the door to walk into wasn't a functional door. And so we may need to think about
how we better do start positions relative to the scene that's drawn." This note is ME1's audit (the skill `first-person-scene-audit`,
research/69's items) done for ME2's first-person conversations and scripted moments (`game/SequelConversationWorld` on ME1's rules in
`core/vr/ConversationWorld`; experimental and off by default, the 3D cinema screen the default: docs/trilogy-plan.md T49), and the
answer to the owner's start-position question. Lane AUD3 audits ME3 at the same time and owns the walking question (its own
research note); both lanes count both questions' cases on their own game.

Everything below that names a scene names it by its conversation key or package path (identifiers only: no dialogue, no game text).
The scans and dumps are the player's game data and stay in `scratch/aud2/` (gitignored).

## 0. Status

| Item | State |
|---|---|
| 1. The census, offline (every ME2 conversation by ME1's kinds and verdicts, the audit's flags) | done: `tools/sequel-scene-census.py --game LE2 --doors` (section 1; AUD3's tool with this lane's start-position flags folded in) |
| 2. Sampled plays, one per kind; the sequels' regression set and its baseline | done: `tools/sequel-conversation-audit.ps1 -Game LE2|LE3`, ME2's set and baseline, two runs, both broken runs caught (section 2) |
| 3. The Miranda scene: which it is, measured; the shape counted; the rule's options | done: `procer_vixen_intro_d`, measured from 1.6 m and 3 m, 55 scenes of its shape, options and a recommendation, `worldStartPlace = scene` built and A/B'd (section 3); the owner chose (b) on 2026-11-28: `scene` is the sequels' default (3.5) |
| 4. Bugs fixed under existing rules, each with an A/B | the walls' line counts actors (a door, a frame), merged into lane AUD3's walk guard (section 4) |
| 5. Docs | this note, T49, G36, docs/systems/conversations-world.md, the beta page, the headset checklist, CHANGELOG |

## 1. The census (offline)

### 1.1 How to run it

```powershell
# the scanner, built privately (the skill game-data-census)
dotnet build tools/conversation-scan/ConversationScan.csproj -c Release -o <private-build> -p:LexDir=<Legendary Explorer> -p:BaseIntermediateOutputPath=<private-obj>\
$g = 'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition\Game\ME2\BioGame'
<private-build>\conversation-scan.exe "$g\CookedPCConsole" scratch\aud2\v2\le2-scan.jsonl --game LE2              # 30 s
# each DLC's CookedPCConsole the same way, scratch\aud2\v2\le2-dlc-<DLC>.jsonl (29 folders, 1 min in all)
<private-build>\conversation-scan.exe "$g\CookedPCConsole" scratch\aud2\all-SFXDoor.txt --game LE2 --class-dump SFXDoor   # doors
python -I tools/sequel-scene-census.py --game LE2 scratch\aud2\v2\le2-scan.jsonl scratch\aud2\v2\le2-dlc-*.jsonl `
    --doors scratch\aud2\all-SFXDoor.txt [--json scratch\aud2\v2\census.json] [--list <kind|verdict|hold|start flag>]
```

The census is lane AUD3's `tools/sequel-scene-census.py` (research/97: ME1's kinds and verdicts, the sequels' verdict, what holds the
player still; its sitting poses come from the scanner's `seatPoses` since that lane) with this lane's start-position flags folded in
(`sceneDoor`, `beyondLeash`, `doorBetween` with `--doors`; ctest `mevr-sequel-scene-census` has their cases). Its docstring is the
rule. The numbers below are that tool on ME2's base game and every DLC (1,225 conversations by full name).

### 1.2 The counts (ME2)

**Kinds (ME1's rule with the sequels' readings, research/97):** of the 625 played in the conversation mode (600 ambient): framed
279, stage 160, free 159, walks 27. **ME1's verdict rule** on ME2's data: screen 280, check 26, world 319. **What the sequels'
module does** (its own verdict, offline): world 434, `noplace` 120 (the presence table), `actedon` 71 (the acted-on table).

Of the 434 held in the world: a wheel 418; Shepard seated in a line 24; a ride (what he stands on moves) 8; the game's black 76; a
scene action 6; the game walks him in a line (a move track, `pace`) 16, past the 4 m circle 7; a trigger near the stage 113; a
walking gesture on Shepard's track with no move track 286 (they never moved his pawn: 1.5). Moments (level matinees moving Shepard
1.5 m or more): 39, all with a director, 30 over 4 m (ME2's ANIMCUTSCENEs park his pawn at the origin and play a stand-in on his
group: research/le2-conversations-in-world.md 6.2).

| Start positions (this lane's question) | played in the conversation mode | held in the world |
|---|---|---|
| a line animates the scene's own door (`sceneDoor`: a door, gate, hatch or shutter group that moves or animates) | 14 | 9 |
| the scene starts as the player opens a door (`doorEvent`: its event's originator a door) | 17 | 12 |
| a placed `SFXDoor` between where the player engages and the owner or the stage (`doorBetween`) | 2 | 1 |
| the owner or the stage more than 4 m from where the player engages (`beyondLeash`) | 62 | 47 |
| the start's script teleports the player first (`teleport`; over 4 m from the event's originator 1) | 16 | |
| **the drawn scene out of reach from where the player engages** (any of the four first) | | **55** (21 by a door) |

**Read the verdicts together.** ME1's verdict rule ("framed, or the game walks Shepard himself during a line": the 3D screen) would
send 280 of ME2's 625 to the screen, because ME2's lines move their camera booms (279 framed by ME1's quarter-of-the-lines rule).
ME1 sent 21 of 491. The sequels' module does not use ME1's verdict: it holds 434 in the world and sends the presence and acted-on
tables' 191 to the screen. That is the right call for "feels like ME1" (ME1 kept six framed scenes in the world once seen,
`SEEN_IN_WORLD`; a moving camera boom is no reason for the 3D screen when the head is the camera).

### 1.3 The walking question's cases on ME2 (lane AUD3's question: research/97 is its record)

Where the owner can meet "not allowed to walk" on ME2 (of the 434 held in the world): the wheel up (418 have a wheel; the stick is
the wheel's while it is up), the 4 m circle (47 with the owner or the stage beyond it from where the player engages; 7 whose line
walks Shepard past it), a seat (24), the game's black (76), a ride (8), a scene action (6); sent to the screen at the start (191); a
trigger's edge (113 with one near the stage; `worldMoveTriggers 2`, the triggers the level's script listens to, is the owner's
choice since 2026-11-28). The owner's walking answers of 2026-11-28 (research/97 section 5.6) keep the wheel up holding the stick
(the wheel-up walk lane AUD3 built behind a switch is removed) and make the seat, the black, a ride and a scene action hold it on
both sequels, the circle following a walk-and-talk. **A sequel-only gap of this
lane's question:** a walk-in opening kept the player where he engaged, the circle there (ME1 moved it to the mark: research/69 item
39): section 3. ME2's walking gestures (286) do not move his pawn (1.5): nothing to meet there.

### 1.4 The shape of the owner's Miranda scene, counted (offline)

Of the 434 held in the world, **55** have the drawn scene out of the player's reach from where he engages (the census's start flags, a
union): **21** by a door (9 whose lines animate the scene's own door, 12 that start as the player opens a door, 1 with a placed door
between), **47** with the owner or the stage more than 4 m from the engage point (13 of them also by a door); 48 of the 55 have a
wheel. By kind: framed 32, stage 17, walks 5, free 1. What the run-time opening makes of each (stay, walk-in, cut) needs the game:
the census knows the engage point and the owner, not Shepard's mark (the stage type's node offsets are in its archetype).

### 1.5 A correction the game made: ME2's walking gestures do not move Shepard's pawn

The scan's `walkGestures` name the gesture animations a line plays on an actor (`DL_WanderWest`, `Wander_LongWalkEnter`,
`DL_EnterWalk5p_Turn90R`); whether one moves the pawn by root motion was [verify] (research/le2-conversations-in-world.md 1.2).
Measured: the pin (`worldShepardStays`) counts every put-back of Shepard after the fact, and in every ME2 conversation held in the
world in this machine's logs (Miranda's first meeting this lane, 100 s including the lines with Shepard's walking gestures; Tali's
reintroduction, Samara's starter, the Normandy's evacuation and Joker's escape in the owner's own session of 2026-11-26) it put him
back **0 times**: his pawn never moved off the player's place by itself. So the 337 (281) above are lines with a walking gesture on
Shepard's track, not walks of his pawn; the drawn scene's Shepard is where the stage puts him (its mark at the opening, and its later
placements, withheld at the source: the records' `sceneWants`). The census keeps the flag, and the records sum every move the pin
undoes (`start.walkM`) in case a scene's gesture does move him.

## 2. Sampled plays and the sequels' regression set

### 2.1 The set and its first baseline

`tools/sequel-conversation-audit.ps1 -Game LE2` (ME1's `conversation-audit.ps1`'s twin, either sequel's set since the merge with lane
AUD3; ME2's `tools/conversation-audit-set-le2.json`, baseline `tools/conversation-audit-baseline-le2.json`, both named
`sequel-conversation-audit-*` when they were written) plays one scene per kind through the sequels' runner and judges it by
`tools/scene_audit.py` unchanged. Run on the fake headset in stretch `20261128-182146-355-LE2-aud2-ab` (`-NoPrep -WriteBaseline`, then
`-NoPrep -Canaries`; restored with 0 differences; about 9 minutes for the set, 3 for the broken runs):

| Scene (kind) | Opening | Findings | Read |
|---|---|---|---|
| `procer_vixen_intro_d` (stage, walks; Miranda's first meeting from the state-100 fixture, 1.6 m) | stay | `face-off-you` Wilson 151 deg; `in-a-line` Jacob (one record); `authored-motion` Shepard's chest 5.2 units at 59 s | Wilson faces Miranda's gun (the authored pose: looks wrong, isn't); the chest's 5 units are research/76's class (T55), small |
| `normw_starter_h` (stage; Samara, Save_0036) | cut | clean (24 records) | |
| Tali's reintroduction, the moment (`ANIMCUTSCENE_ProFre_200_TaliReIntro`) | moment | `person-not-drawn` Jacob 6.6 s and `look-at-body` Tali, both at `moment-end` | known (research/le2-conversations-in-world.md 9.6): the cut to the conversation, his pawn parked at the origin |
| `profre_tali_intro_d` after it (stay) | stay | `face-off-you` 42-43 deg for Prazza, Jacob, Miranda; `in-a-line` | known (10.5): the squad's bodies face the owner, the look turns the head only so far |
| `profre_tali_intro_d` walk-up from 8 m (free; the circle and the squad) | walk in | `squad-behind` Jacob 164, Miranda 167 deg at the opening; `in-a-line` Miranda | known (10.5): before the formation has gathered |

Baseline: 4 scene keys (the reintroduction's conversation and the walk-up share `LE2:profre_tali_intro_d`; the walk-up plays last and
is the one kept; the moment keeps its matinee's name since this lane, so its key is stable across runs). **The broken runs:**
`person-vanished` (`mevr convo hide person on`, Samara) caught by `person-not-drawn` (3.9 s); `owner-walks` (`mevr convo circle
ownerwalks on`, Tali) caught by `owner-walked`; exit 0.

**The second run** (after the merge with lane AUD3, stretch `20261128-191438-004-LE2-aud2-doors`, `-Game LE2 -NoPrep`): every scene
as the baseline but Miranda's, where Jacob's circle walk ended 0.38 m from the player's eyes and between him and Miranda (`too-close`,
`speaker-hidden`, faces off the eyes median 33 -> 55 deg): the circle's AI arrivals vary from run to run with the circle's code
unchanged (2.2 item 1; the merge changed the walk, not the circle). **The baseline's Miranda entry is the union of the two runs**
(those two findings and the 55 degrees added by hand, `tools/conversation-audit-baseline-le2.json`), so the set gates the rest; judge
a change near the circle by two runs.

Normal numbers on ME2 (these runs): Shepard's drawn head 0.05-0.14 m from the eyes after the opening (ME1's 0.06-0.17); a face meant
for the player 7-15 degrees off the eyes (Miranda, Tali); the squad's bodies 42-44 degrees (they face the owner).

### 2.2 What the runs found that the rules name

1. **The circle can stand people in the doorway between the player and the scene** (Miranda's walk-in from 3 m, variant B): the
   formation round the player toward the owner (Miranda, beyond the doorway) put Wilson at (5113, -16888), in the doorway on the line
   to her: `speaker-hidden` (Wilson between Miranda and the player) and `in-a-line`; Wilson and Jacob then stood 1 m apart in the
   doorway, closer than two clearances, so `cw::KeepClear` held the stick (1.61 m walked of a 4 s push). In variant A the same
   formation stood Wilson north of the line (5110, -16805) and the stick walked 4.19 m through the doorway to 0.40 m from Miranda
   (`too-close`). Why Wilson's place differed between the two runs is [verify] (the formation's plan is logged as `circle: the
   clusters`; the AI's arrival point is the walk's). A finding for the circle, not the start-position rule: `cw::PlanFormation` scores
   lines of sight between the player and the people, not the way between the player and a scene beyond a doorway. Not fixed here.
2. ME2's walking gestures never move Shepard's pawn (1.5).

## 3. The Miranda scene: start positions against the drawn scene

### 3.1 Which scene it is

**`procer_vixen_intro_d_dlg`** (package `BioD_ProCer_300ShuttleBay`, Lazarus's shuttle bay; its start `LS100_LS110_Goto_Miranda.
SFXSeqAct_StartConversation_0`, stage `BioStage_2` of type `ST_procer_vixen_intro_d` at (5038, -16889, 1248), owner
`SFXPawn_Miranda_1` at (4766, -16851, 1331), nodes: the player, Wilson (`hench_wilson`), Miranda, Jacob as a puppet). How it starts
(`conversation-scan --sequence BioD_ProCer_300ShuttleBay:LS100_LS110_Goto_Miranda`): after the mechs (level state 100) the player
uses **`SFXPointOfInterest_3`** at (4990, -16896, 1384), a point of interest standing in a doorway, with A; the level state goes to
110, `CheckLevelState` fires `LS110`, which turns Miranda on (`BioSeqAct_ModifyPropertyPawn`, Active) and starts the conversation.
**The doorway's door is the scene's, not the level's:** the conversation's first lines carry a `door` group whose move track slides an
actor at (4982, -16878, 1365) 58 units sideways (and a `DoorHolo` toggle); the level's placed doors there are `SFXDoor_0` (6255,
-16900, the way from the bay) and `SFXDoor_14`, none at the point of interest. So on foot the doorway never opens: it is a point of
interest the player uses, and only the scene's line slides it open. That is the owner's "the door to walk into wasn't a functional
door". (The other Miranda scenes the data offered: `procer_vixen_briefing_d` at the Minuteman Station, a free conversation started
by the arrival's script with Miranda 15-17 m from the arrival point; `norvx_starter_h`, her Normandy office, seats Shepard. Firing the
Minuteman start by console started nothing in the state-120 fixture; neither has a door of its own.)

### 3.2 Measured from 1.6 m (fake headset, stretch `20261128-173545-771-LE2-aud2b`)

`lazarus-fixture.py --state 100` (new this lane) wrote the test career's `Save_0991` from BETA9's state-90 fixture with Shepard 1.6 m
east of the point of interest facing it; `conversation-world.ps1 -Start a -FaceYaw 180 -Pitch -30 -Stances -Hands chest -Replies`:

1. A used the point of interest; `conversation 1 (... procer_vixen_intro_d_dlg) begins: shown in the world, first person`.
2. The opening: **stay** (`the stage put Shepard 146 units from where the player stood`, the stay limit is 150), the eyes the view on
   foot. The record's `start`: the mark (5176, -16753), 1.46 m, in sight, nothing between. His head bone stood 3.17 m from his pawn
   for 1.9 s after the stage's teleport (the opening waited for his mesh, lane FPC6's rule), the drawn head then 0.13-0.14 m from the
   eyes all scene.
3. The scene: the doorway open, **Miranda beyond it in the hangar, her back to the player, her gun on Wilson to the right**
   (snapshot `2026-11-28_17-40-19-859-left.png`), then turned to the player (`17-40-41-111`: 7-15 degrees off his eyes when she
   speaks to him). Everyone drawn (`drawnAgoS` 0.03). The stage asked Shepard onto its marks 6 more times (withheld at the source,
   the last 1.67 m from the player's place), people 7 times; the pin put him back 0 times.
4. Findings (`findings.txt`): Wilson `face-off-you` 148 degrees (he faces Miranda's gun, the authored pose), `authored-motion` on
   Shepard's chest at 101 s. The wheel's first reply loops back (the runner's `-Replies` picks it each time): 60 s of the scene is
   enough for the set.

So from where the fixture stands, 1.6 m from the panel, the scene starts in the doorway and plays well in first person. The owner's
case is the player who engages from further back in the corridor: the opening then is a walk-in (the mark 1.5 m or more away, in
sight) or a cut (out of sight: the door not yet slid open), and on the sequels a walk-in keeps the player where he engaged with the
4 m boundary there, facing a doorway the scene composes beyond.

### 3.3 The A/B: `worldStartPlace` player against scene (stretch `20261128-182146-355-LE2-aud2-ab`)

The steps (a stretch open: `prep.ps1`, `launch.ps1`): load the scene (Miranda: the state-100 fixture as the test career's
`Save_0991`, then `mevr instances SFXGame.SFXPawn_PlayerVanguard` and `mevr setloc 0 5290 -16896 1331`; Tali: as the set's walk-up),
`mevr convo startplace player` and the pre-merge `mevr convo walls off` (A, today's) or `startplace scene` and `walls on` (B; since
the merge with lane AUD3 the walls are the walk guard's, `mevr convo walkguard doors on|off`, section 4), then
`conversation-world.ps1 -Holder <you> -Start a -FaceYaw 180 -Pitch -15 -Seconds 36 -Every 6 -Stances -Hands chest -Walk 4` (Miranda;
Tali with the set's `-Before` and `-Start fire:...`; the stick pushed forward 4 s after the first snapshot); read the opening lines,
the records' `start` and `player.boundary`, the end line's `walked`.

| | Miranda, pressed from 3 m (`mevr setloc 0 5290 -16896 1331`, A at the panel) | Tali's walk-up, her start fired 8 m away |
|---|---|---|
| the opening (both) | walk in: the mark 1.83 m away, in sight, `between: nothing` | walk in: the mark 4.06 m away, in sight, nothing between |
| A (player) | the boundary around where he engaged; walked 4.19 m through the open doorway into the hangar, to 0.40 m from Miranda (`too-close`) | the boundary there; walked 2.93 m before the conversation ended (10.9 s) |
| B (scene) | `the scene's place ...: a walk-in to Shepard's mark 1.83 m away`, the boundary around the mark, `convo: marker: ... 1.83 m from the player`; walked 1.61 m, held by Wilson and Jacob in the doorway (2.2 item 1) | the same and the marker at 4.06 m; walked 2.93 m (to 0.8 m from the mark) before the end |
| the stage's later places for Shepard | withheld at the source, all within 1.5 m of the opening's mark: nothing decided | none |

**What it shows:** the rule acts where it should (the boundary and the ring at the mark, in both scenes; nothing at a stay), and
changes nothing else (the openings, the circle and the conversation's length are the same in A and B). Neither scene needed the
boundary's move (both marks within 4.1 m of where the player engaged), so the A/B shows the mechanism, not a rescue: a scene whose
mark is beyond 4 m (47 of the census's 55) is where it would differ. **Not seen:** a later stage placement beyond 1.5 m at rest (the
"other space" branch: a move under a dip), and a mark beyond 4 m.

### 3.4 Why the sequels strand the player (the code) and what ME1 does

`game/SequelConversationWorld`'s opening calls ME1's `cw::DecideOpening` (stay within 1.5 m; walk-in when the mark is in sight, on a
floor, within 40 m and 6 m up or down; cut otherwise), but **a walk-in is a stay there**: `gC.pin` (Shepard's kept place and the
player's) is where the player stood, `gC.mark` only notes the mark (the floor marker's waits source reads it), and the stick's
boundary (`worldMoveLeashM` 4 m) stays around where the conversation began. ME1's walk-in is the player's own walk to the mark: the
boundary moved to the mark (research/69 item 39, "around where the conversation began it stopped the player 4 m out"), ME1's step
checks the floor and walls (`LineOfSight` at waist height) and the trigger guard, and a mark inside a trigger is walked by the view
(`worldWalkInWay`). The guided walk is off (`worldWalkInS = -1`, the owner's 2026-11-19 answer); the floor marker for a walk-in's mark
was the owner's fallback idea of 2026-11-10 (research/69 "The view walks": "a marker on the floor at the mark"), built since only
for a moment's walk end, the black move and the waits. **ME1 does not show the fault** (its walk-in boundary is the mark's; its
council hearing, 21 m, was the case that made item 39), but has no marker at a walk-in's mark either. **The sequels' step had no
wall check at all** (section 4): the pin moved wherever the stick pointed, and the held view (pin plus the eyes) with it.

### 3.5 The rule's options (for the owner)

Counts are the census's (section 1.4; 55 held in the world have the drawn scene out of reach from the engage point: 47 beyond the
4 m circle, 21 by a door, 13 both).

| | Option | What the player sees | Scenes it serves |
|---|---|---|---|
| a | Keep today's (the player stays where he engaged; the boundary there) | the scene composed round a mark he cannot reach beyond 4 m; a scene door that is a panel | none of the 55 |
| b | **The scene's place, ME1's walk-in on the sequels** (recommended, built as `worldStartPlace = scene`; the owner's choice of 2026-11-28 and the default since) | a walk-in opening: the boundary around Shepard's mark and a pale ring on the floor there; he walks in himself (no walk past a wall or a closed door: the scene's door is open once its line slides it); out of sight or behind a door at the opening: ME1's cut, as today. The stage's later places for Shepard (withheld), once at rest, judged the same way: in the same space a walk-in there, another space a move under a dip | the 47 beyond the boundary and the 21 by a door (55) |
| c | The view walks in alone (`worldWalkInWay = view`, ME1's walk-in by the view) | the view carried or walked to the mark while his body waits there hidden | the same; a moved view the owner has not liked |
| d | Always start at Shepard's mark when the opening's composition is another room (a cut whenever a door or the boundary lies between) | one dip at the opening, then the scene as authored | the 55, at the cost of a dip in scenes the player could have walked into |
| e | Keep the player and bring the scene: the circle walks the people to him (the owner too) | the scene re-staged where he stands; the authored composition (Miranda in the doorway, the hangar) lost | the 47; not the scene doors |

**The owner's answer, 2026-11-28: (b)** ("Let's use your recommendation."). Since lane WALK1 the same day `[Cinematics]
worldStartPlace` defaults to `scene` on the sequels (`game/SequelConversationWorld.cpp`, `Settings::startPlaceScene` and its
`RefreshSettings` read: anything but `player` is `scene`); `player` stays the setting's other value and `mevr convo startplace
player|scene|auto` stays. ME1 is not part of the answer: no ring at its walk-in's mark (an ME1 batch). When the scene's place moves
the walk's circle (a walk-in to a later place, a move under a dip), the circle that follows a walk-and-talk starts again round it
(research/97 section 5.6). The run with the default is in the Log.

**Recommendation: (b)** (built behind `worldStartPlace = scene`, then `player` by default; the A/B is 3.3): it is ME1's rule (no new kind of behaviour on the sequels), the player is never moved by the game within
one space (the owner's 2026-11-10/11 rule), a different space still dips (2026-11-09), and the marker is the fallback the owner
named. Would it be ME1's too: the walk-in part already is; the marker at a walk-in's mark and judging the stage's later places would
be new on ME1 (an ME1 batch with its regression set; not built there).

## 4. Fixed under existing rules, with an A/B

1. **The stick's step passed walls and closed doors** (ME1's walk passes neither, research/59): the sequels' step had no wall nor floor
   check; the pin went where the stick pointed and the held view (the pin plus the eyes) with it. Lane AUD3 brought ME1's guard to the
   sequels at the same time (`game/SequelWalk.inc`, research/97: floor, ledges, walls by `Actor.FastTrace`, the script's triggers);
   this lane's part, merged into that guard, is **the walls' line counting actors**: `Actor.Trace` with `bTraceActors` (a door, a
   static mesh collection, people passed: `cw::KeepClear` walks round them) from his centre to 35 units past the step, the refusal
   naming the actor. `mevr convo walkguard doors off` is the world-only line (FastTrace). **The A/B** (stretch
   `20261128-192936-966-LE2-aud2-doors2`; Tali's walk-up, the stick pushed 3 s north toward `SFXDoor_5` 3 m away, the trigger guard off
   as a test aid, `mevr convo walktriggers off`, because with it on both pushes stopped after 0.19 m at `BioTriggerStream_10`, stretch
   `...-191438-004-LE2-aud2-doors`): doors off walked 2.97 m and was stopped by the floor rule (`a ledge or a step past 60 units`) at the
   doorway; doors on walked 2.64 m and was stopped by `a wall: StaticMeshCollectionActor_1369` (the doorway's frame, which the
   world-only line passed). Neither reached the door's own actor: a scene where only an `SFXDoor` stands in the way (no frame, no
   ledge, no trigger before it) was not found within a conversation's 4 m. In open floor no false refusal in nine pushes (Miranda's
   doorway, the bay north and south 3.7 m, Tali's room). Not the owner's Miranda fault (the doorway was open in every run).
2. **The records' `start`** (where the player stood, the mark, its distance and sight, the first actor between them, the summed moves
   the pin undid, the start-place rule's decisions) and the opening's log line: a measure, no behaviour.

## 5. Not verified; for the owner's headset

- Where the owner pressed A in his own Miranda run (no log of it survives: the ME2 log on the machine is his 2026-11-26 Normandy
  session); the fake headset's runs pressed it 1.6 m and 3 m away and the scene played in the open doorway both times.
- `worldStartPlace = scene` (the default since 2026-11-28) with a mark beyond 4 m, and its "another space" branch (a later stage
  placement at rest, out of sight: a move under a dip): not met in the runs.
- A closed `SFXDoor` as the only thing in the stick's way (4.1).
- Everything in notes/headset-checklist.md's "ME2's first-person audit and start positions" lines: the ring and the walk-in by feel,
  the stop at a wall or door.

## Log

- 2026-11-28 17:2x: scans (ME2 base and DLC, hands census, SFXDoor and point-of-interest dumps) and the first census.
- 17:30, 17:35: stretches `aud2a` (stopped: a load the level's autosave failed by descriptor) and `aud2b` (Miranda from 1.6 m; the
  Minuteman's briefing fired nothing).
- 18:21-18:46: stretch `aud2-ab`: the start-place A/B (Miranda from 3 m, Tali's walk-up), the set's first baseline, both broken runs
  caught.
- 18:54-19:07: stretch `aud2-walls` (pre-merge walls A/B in Miranda's bay: open floor, no wall met).
- 19:00-19:14: merged main (lane AUD3), conflicts resolved as the coordinator asked; build-trilogy 93/93, build-mono 93/93.
- 19:14-19:27: stretch `aud2-doors`: ME2's set after the merge (the Miranda entry's circle variance; the baseline's union); the doors
  pushes stopped at a trigger.
- 19:29-19:33: stretch `aud2-doors2`: the doors A/B with the trigger guard off.
- 20:21-20:29 (lane WALK1, after the owner's answers): stretch `20261128-202145-959-LE2-sequel-audit`, the set's Miranda entry
  (pressed from 3 m back since this lane) and Samara with the defaults: Miranda opened as a walk-in with the boundary round Shepard's
  mark 1.83 m away and the ring on it (`worldStartPlace = scene` by default), the stick walked 1.12 m toward it in 4 s; findings the
  baseline's union; Samara clean; 0 regressions, the baseline's Miranda entry's opening now `walk in`; restored with 0 differences.
  The walking rule's run is research/97 section 9.
