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
| 6. The circle's walkers in the way (lane CIRC1, the owner's "Run the fix") | fixed: the cause (the AI's short stop taken for an arrival), `cw::InTheWay` and the walk on, `worldCircleClear`, the A/B and the canary, the runs (section 6) |
| 7. Lane RUNS1's top six ME2 faults (lane FIX2, the owner's "Start on both lanes") | each cause found (section 7): three fixed as bugs (an authored formation kept is kept, the absent rule's sight range, the audit's not-drawn at a cut), one built as an option (the squad beside the player when its ring walk is refused), the rest the runner's pushes, the runner's start or the scene's own pose; **the game plays still owed** (7.3: game runs stopped for the owner's headset session) |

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
   **Found and fixed by lane CIRC1 (section 6):** not the plan's places nor variance in where they lie, but where the AI's walk
   stops: ME2's `MoveToGoal` gave each of these walks up 0.8-1.1 m short after it bumped round Shepard's pawn, and the module took
   the stop for an arrival; a walk that ends in the way now walks on.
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

## 6. The circle's walkers in the way (lane CIRC1, 2026-11-28; the owner: "Run the fix")

### 6.1 The cause (read from the three Miranda runs' logs and records)

Section 2.2 item 1 read the doorway finding as run-to-run variance in where the game's AI walkers arrive. The records say which
variance and why it ends in the way. In every Miranda run the squad stood behind the player in the corridor (east of him, x > the
eyes), the circle's two side places a metre either side of the line from the eyes to Miranda, so every walk passed Shepard's pawn
(0.35 m behind the drawn eyes, its collision cylinder there):

| Run (stretch, folder) | Walker (kind) | From -> its place | Closest pass to Shepard's pawn | Where the walk ended | What the module made of it |
|---|---|---|---|---|---|
| `aud2-doors`, `convo-procer_vixen_intro_d-192134` (from 1.6 m, a stay) | Jacob (squad) | (5210, -16878) -> (5007, -16799) | 0.39 m | (5087, -16871): 1.08 m short after 1.23 m, **0.38 m from the eyes**, 0.28 m from the line to Miranda | `walk ended 1.08 m from its place ... (the AI's own stop): near enough` (`kNearUnits` 160) |
| `aud2-ab`, `convo-mir3m-B-183139` (from 3 m, a walk-in) | Wilson (circle) | (5424, -16846) -> (5082, -16806) | 0.65 m | (5113, -16888): 0.88 m short, **0.16 m from the line** to Miranda, 1.42 m from the eyes | `arrived 0.88 m from its place` (ME2's goal walk: the AI cleared its goal within `kGoalArriveUnits` 90) |
| `sequel-audit` (lane WALK1), `convo-procer_vixen_intro_d-202555` (from 3 m) | Wilson (circle) | (5338, -16933) -> (5094, -17006) | 0.49 m | (5118, -16915): 0.94 m short after 2.21 m (a 1.6 m straight line), **0.11 m from the line**, 1.38 m from the eyes | `near enough` |

The walks that passed nobody arrived 0.28-0.30 m from their places in the same runs (Jacob to either side place, Wilson from 5.8 m
when he passed 0.68 m off). So: **ME2's `MoveToGoal` gives a walk up 0.8-1.1 m short when it bumps round Shepard's pawn, and
`game/SequelCircle.inc` `StepWalkers` took any stop within 0.9 m (the AI's own arrival) or 1.6 m (its "near enough", lane FPC6) for an
arrival, wherever it was.** The squad comes from behind the player, the corridor puts the line to Miranda through its middle, so
the stop lands in his face or on that line; in variant B Wilson on the line and Jacob at his place stood 0.97 m apart across the
corridor, closer than two of the walk's clearances (0.7 m each), so `cw::KeepClear` held the stick after 1.61 m. Which walker comes
from where (the conversation's start moved Wilson 3.0-5.6 m and the put-back returned him where he stood) and which place the plan
gives him is the run-to-run variance. The plan's places were good: each was reached by the other walker in another run.

**ME1** counts only 25 units as an AI walk's arrival (`game/ConversationWorld.cpp`, `kAiArriveUnits`); a walker the AI stalls (no 8
units in 2 s) or that runs out of time stays where it got to, which could be in the way the same way, but ME1's regression set has
never shown `too-close` or `speaker-hidden` (its baseline, 2026-11-13). The fault found is the sequels' acceptance; the rule is in
the shared core so ME1 can take it in an ME1 batch with its regression set.

### 6.2 The fix

ME1's rule kept (nobody stands between the player and the one speaking, nor in his face), applied where a walk ends (docs/systems/
conversations-world.md "The circle's walkers out of the way"):
1. The core, `core/vr/ConversationWorld`: `cw::InTheWay(eyes, at, speakers, WaySettings)` names a resting place in the player's face
   (nearer the drawn eyes than `worldMoveClearM`, 0.7 m) or between the eyes and a speaker (within 0.7 m of the line of sight,
   between them, more than 0.3 m from either end); `cw::AsideCandidates(...)` lists where such a walker can step to (its place, then
   points 0.4-2.2 m round where it stopped, out of the way by 0.25 m more and 0.75 m from everyone, nearest its place with a short
   walk). Unit-tested on the runs' recorded places (`tests/ConversationWorldTests.cpp` `TestClearOfWay`).
2. `game/SequelCircle.inc` `WalkOnOutOfTheWay`, called where `StepWalkers` ends a walk: the speakers are the owner, who speaks and is
   spoken to now and the plan's speakers; at its own place (within 0.5 m) only the face counts. In the way, the same walker entry is
   queued again 0.4 s later: to its place once (not in the player's face, a floor there, `BlockerBetween`'s line to it clear of
   walls and doors), else to the first aside candidate with a floor and a clear line (at most 16 tried); at most three walks on,
   then it stays and the log says so. ME2 walks each leg with the same goal actor (`StartToGoal`), ME3 with `MoveToSlot`.
3. Switches: `[Cinematics] worldCircleClear` (1), `mevr convo circle clear on|off|auto` (off judges and logs only: the A/B); the broken
   run `mevr convo circle inway on` (each walk's first leg aimed 45% of the way from the eyes to the owner) and ME2's set's canary
   `walker-in-the-way` (the guard off and that switch: `speaker-hidden`, `in-a-line` or `too-close` must be found).
4. Records: each person's `walk` has `place`, `onward` (walks on) and `inWay` (why the last); the circle's end line `came to rest in
   the way N (walked on to the place N, stepped aside N, left there N; worldCircleClear on|off)`.

ME1 unchanged by its compiled code: the LE1 mod's 252 objects built in `build` with main's `core/vr/ConversationWorld.hpp/.cpp`
and with this branch's, compared by their non-debug sections (COMDAT-keyed, associative unwind data by the function, relocations by
symbol): 250 identical, `Mod.obj` by its `__DATE__`/`__TIME__` strings only, `core/vr/ConversationWorld.cpp.obj` by 180 sections only
on the branch's side (`InTheWay`, `AsideCandidates`, `Name(InWay)`, their `std::stable_sort` and `vector` instantiations, unwind data
and strings), none changed or removed; `game/ConversationWorld.cpp.obj` (ME1's module) identical. So ME1's regression set was not run.

### 6.3 The runs (fake headset, stretch `20261128-212014-414-LE2-circ1`)

`prep.ps1 -Holder CIRC1 -Tag circ1` (build-trilogy at this lane's commit, the mod hot-reloadable), `launch.ps1`, then each run
`tools\sequel-conversation-audit.ps1 -Holder CIRC1 -Game LE2 -NoPrep -Only LE2:procer_vixen_intro_d` (the set's Miranda entry: the
state-100 fixture in slot 991, Shepard put 3 m back at (5290, -16896), A at the panel, 60 s, the wheel's first reply) and its
`walker-in-the-way` canary with `-Canaries -Canary walker-in-the-way`; the circle's lines read with `tools\mevr-log.ps1 -Game LE2 -Tag
'conversation world'`, each record's places with a private reader of `%LOCALAPPDATA%\MEVR\stances`.

| Run (folder `convo-procer_vixen_intro_d-<time>`) | Guard | Push | Where the walks ended, and what came of it | The player walked | Findings (`scene_audit`) |
|---|---|---|---|---|---|
| 1 (`212338`) | on | 4 s | Wilson (circle, 3.4 m from behind) `arrived 0.88 m from its place, between you and Miranda (0.15 m from the line)`: walked on 0.88 m, `out of the way now` 0.28 m from its place 1.4 s later; Jacob (squad) at its place 0.29 m | 4.26 m, past Miranda (below) | `in-a-line`, `speaker-behind`, `speaker-hidden` (Miranda between Jacob and the player): the player's walk past her; `face-off-you`, `authored-motion` |
| 2 (`212601`) | on | 1.5 s | Wilson 0.79 m short, 0.23 m from the line: walked on, 0.29 m from its place; Jacob 0.29 m | 1.82 m, between Wilson and Jacob | `in-a-line` (seen from Jacob, the player and Wilson: the player in the group's middle), `face-off-you` (Wilson, the authored gun pose), `authored-motion`; 0 regressions |
| 3 (`213030`) | on | 0.8 s | Wilson 0.79 m short, 0.23 m from the line: walked on, 0.29 m; Jacob 0.29 m | 1.00 m | `face-off-you` (Wilson 137 deg), `authored-motion`; faces off the eyes median 32 deg; 0 regressions |
| 4 (`213531`) | on | 0.8 s | Wilson to the south place this time (3.0 m), 0.29 m from it, no stop in the way; Jacob 0.30 m | 0.93 m | `face-off-you` (Wilson 161, Jacob 38 deg), `authored-motion`; median 38 deg |
| 5 (`214008`) | on | 0.8 s | Wilson 0.30 m from the north place, no stop in the way; Jacob 0.28 m | 0.89 m | `authored-motion`, `face-off-you` (Wilson); median 36 deg |
| A/B off (`214436`) | off (`mevr convo circle clear off`) | 0.8 s | Wilson to the south place, 0.29 m from it: no stop in the way, so nothing to leave there; Jacob 0.28 m | 0.98 m | `face-off-you` (Wilson 147, Jacob 37 deg), `authored-motion` |
| A/B off again (`220228`) | off | 0.8 s | Wilson 4.7 m to the north place, 0.28 m from it; Jacob 0.29 m: no stop in the way | 0.93 m | `face-off-you` (Wilson 67 deg) |

The short stop came in 3 of the 5 guarded runs, each time Wilson walking to the north place (run 5's walk there arrived). Runs 4 and
5 and both off runs had none, so the natural off runs show nothing (two sampled, then stopped); the "before" side of the natural case
is the three runs of 6.1, the same scene on the code before this lane. The deterministic A/B is the broken run, the same scene with
each walk's first leg aimed onto the line to Miranda (`mevr convo circle inway on`):

| Run | Switches | Where the first legs ended (the line point 45% of the way to Miranda), and then | Findings |
|---|---|---|---|
| the canary `walker-in-the-way` (`214902`) | `inway on`, `clear off` | Jacob (squad) 1.15 m from its place, 0.06 m from the line; Wilson 0.58 m from its place, 0.46 m from the line: both `it stays there (worldCircleClear off)` | `speaker-hidden` (Jacob between Miranda and the player), `in-a-line` (Wilson and Jacob seen from the player), `authored-motion`: caught |
| the same with the guard on (`215224`) | `inway on`, `clear` default (on) | Jacob 1.16 m from its place, 0.06 m from the line: `walks on to its place`, `out of the way now` 0.28 m from it 1.8 s later; Wilson 0.73 m, 0.27 m from the line: walked on, 0.29 m from its place 1.3 s later | `face-off-you` (Wilson 144, Jacob 39 deg), `authored-motion`: no `speaker-hidden`, `in-a-line` nor `too-close`; 0 regressions |

**The rest of ME2's set** with the guard on (`-Only LE2:normw_starter_h,LE2:profre_tali_intro_d`): Samara's starter 0 findings; Tali's
reintroduction (the moment and its conversation: BioPawn_1 and Miranda walked 1.7-1.8 m into the oval and Jacob 1.8 m to the
squad's place, each 0.26-0.28 m from its place, nobody in the way) and the walk-up (BioPawn_1 and Miranda 0.29 m from their places;
Jacob's 7.3 m squad walk stalled at once, as in lane AUD2's run of the same entry: not in the way, so left): **0 regressions** against
the baseline. The guard's "steps out of the way" leg (`cw::AsideCandidates`) was not needed in any run: every walker in the way could
walk on to its place.

**The set's push.** The entry pushed the stick forward 4 s after the first snapshot (lane WALK1, when the doorway was held by
Wilson: it walked 1.12 m). With the doorway clear (run 1) the same push walked the player 4.26 m, past Miranda at 0.8 m and on into
the hangar: `speaker-behind`, `in-a-line` and `speaker-hidden` (Miranda between Jacob and the player) came from the player's own walk
past the owner, not from the circle. A 1.5 s push (run 2) walked 1.82 m, into the middle between Wilson and Jacob (`in-a-line` seen
from Jacob). The entry now pushes 0.8 s (about the metre the walk-in's first runs walked). ME1's walk lets the player pass the owner
at the walk's clearance (`cw::KeepClear`, 0.7 m) anywhere inside the 4 m boundary: a player who walks past whom he talks to makes
those findings himself, which the audit does not tell apart from a placed person (`turnedDeg` excuses only the right stick's turns).

**The scene ledger** (research/98, merged from main the same evening): `tools/scene-ledger.py run --game LE2` over lane SCN1's ME2
scans with main's `mevr-scene-predict` and with this branch's, then `diff`: **581 scenes before, 581 after, 0 rose, 0 fell**. As it
must be: the predictor plans the places (`cw::PlanFormation`, `cw::JoinCircle`), which this lane did not change, and does not model
where the game's AI ends a walk, which is where the fault was. For Miranda's scene it predicts no finding (a square, a walk-in 2.5
m), while its observed findings (19 judged plays, the broken runs included) hold `too-close` in 8% and `speaker-hidden` in 16% of
them: the plan was right and the arrivals were not, the same reading as 6.1.

### 6.4 To check a change near the circle (steps)

1. Build `MEVR-LE2-mod` in `build-trilogy` (`tools\build.ps1 -Tree build-trilogy -Target MEVR-LE2-mod`); the unit rule is
   `mevr-tests` (`TestClearOfWay` in `tests/ConversationWorldTests.cpp`).
2. Open a stretch (the skill `sequel-run`: `prep.ps1 -Holder <you>`, `launch.ps1 -Holder <you>`), then play Miranda's entry three
   times: `tools\sequel-conversation-audit.ps1 -Holder <you> -Game LE2 -NoPrep -Only LE2:procer_vixen_intro_d`. Each run prints its
   findings and the comparison with `tools/conversation-audit-baseline-le2.json`; `too-close` and `speaker-hidden` must not appear.
   A load of the fixture can wait 180 s on the save descriptor (the level's autosave) and then go on: not a failure.
3. Read what the walks did: `tools\mevr-log.ps1 -Game LE2 -Tag 'conversation world'`, the lines `came to rest ... it walks on`, `is
   out of the way now`, and the circle's end line `came to rest in the way N (walked on to the place N, stepped aside N, left there
   N; ...)`. `left there` above 0 with the guard on is a walker the guard could not move: read its line (`after walking on 3
   times` or `nowhere near is out of the way`).
4. The A/B: `tools\console.ps1 "mevr convo circle clear off"`, play the entry once (the walk ends where the AI stopped; the log says
   `it stays there (worldCircleClear off)`), then `"mevr convo circle clear auto"`. The deterministic broken run:
   `tools\sequel-conversation-audit.ps1 -Holder <you> -Game LE2 -NoPrep -Canaries -Canary walker-in-the-way` must print `caught by`.
5. The rest of the set once (`-Only LE2:normw_starter_h,LE2:profre_tali_intro_d`): 0 regressions. Close the stretch with
   `finish.ps1 -Holder <you>` (restored hash for hash).

## 7. Lane RUNS1's top ME2 faults, each to its cause (lane FIX2, 2026-11-29; the owner: "Start on both lanes")

The faults are research/98 section 11.5's (stretch `20261129-072052-263-LE2-runs1-le2`). Each was read from that stretch's records
(`%LOCALAPPDATA%\MEVR\stances`, 2026-11-29 07:20-09:35) and log, then fixed with an A/B where it is a plain bug under the rules
already standing, or brought back as an option. Identifiers only. **How the runner plays a reach scene matters for every row**
(`tools/le2-halcyon-run/conversation-walk.ps1`, lane RUNS2's file): 4 s after the begin it pushes the stick forward 3 s, at each
wheel forward again (held: the wheel is up), and after each pick back 3 s, so the player walks up to the 4 m boundary forward and
back in most plays (`walkedM` 3-6.6 m in the rows below); in a reach start the player stands where the route's walk stopped,
facing the route's `face`, and the start is the level's script fired (no A in 8 of the 9 reach scenes).

### 7.1 The causes

| # | Scene, rule (plays) | Cause | Kind |
|---|---|---|---|
| 1 | `noras_starter_h`, `person-not-drawn` (2 of 3) | Thane sits at his table; the route stopped the player beside and behind his chair facing away (yaw -93, Thane's back at 107 degrees) and the push walked him 3.2 m further. Thane was never in view for 38 s, so never drawn; at 38.4 s the scene's dip sat Shepard in the chair across the table facing him, and the record written in that tick (`moved`, its `cut` counter 21 -> 22) found him in sight "not drawn for 38.4 s" before any frame had drawn the new view; 0.5 s later (`after-dip`) he was drawn (0.03 s). The third play's records fell either side of the cut. | the audit's (a record at a cut): **fixed** |
| 2 | `procer_wilson_intro_d`, `in-a-line` (3 of 3) | The cut opening stands the player at Shepard's mark at Wilson's console, 0.9 m from Wilson and Jacob side by side (at 2 and 39 degrees: no line). The runner's back push after the pick walked the player 4.0 m straight back; from there the two, 0.65 m apart, stand within 8 degrees of each other: in a line by the rule's 20 degrees for three people. Nobody of the scene moved. | the runner's push (the player's own walk) |
| 3a | `procer_wilson_intro_d`, `face-off-you` (3 of 3) | Wilson works bent over his console (head bone 0.2-0.3 m under his pawn's centre, 0.8 m ahead of it, the face pitched 46-66 degrees down before any look) and never turns his body (yaw 146 all scene); the game's own look at Shepard (rank 99999) lifts the head only to 23-31 degrees down while the eyes are 11-16 degrees above it: 41-56 degrees off. Jacob, a bystander looking at Shepard, 48-68 degrees off with his body at 84 degrees to the player; ME1's re-face never acts at a mark (within 1 m of where the stage composed Shepard) nor past 4 m (the runner's walk). | the scene's authored pose (kept) |
| 3b | `noras_starter_h`, `face-off-you` (3 of 3) | Thane seated (head 0.25 m over his place), facing the chair across the table; the player behind and beside him (row 1's start) and 2.9-3.5 m away after the push: the head turns 62-68 degrees short. Seated people keep their seats and never re-face. | the runner's start and push |
| 3c | `profre_illusive_d`, `face-off-you` (3 of 3) | The Illusive Man's video call: the stage put Shepard 286 m from where the player stood and the Illusive Man 284 m from Shepard. The presence rules (`cw::PresenceAtOpening`) found the owner "in sight" (the trace found nothing across the void between the two sets) and held the call in first person, the player facing a figure 284 m ahead (his face 157-171 degrees off, looking at his authored `BioLookAtTarget_2`, which the audit counts as meant for the player); its twin on Lazarus (`procer_illusive_intro_d`, the same set 284.4 m away) was out of sight and went to the 3D screen in 3 of 3. A real player meets it the same way: the trace runs from Shepard's mark to the owner, wherever he stood. | the presence rule's sight (a line across a void): **fixed** |
| 3d, 4 | `profre_tali_intro_d` after the reintroduction, `face-off-you` and `speaker-hidden` (3 of 3) | The authored formations' rule found the quarians' rank (BioPawn_1, BioPawn_2, BioPawn_3) in 2 of the 3 plays, logged "the scene's places are kept, nobody is moved into a circle", and on the next tick the circle formed anyway: `FormSequelCircle` returns false once after the judgement and forms on its next call (ME1 stops both the circle and the squad there: `CircleOn` is false once `gC.authoredKept`), so Prazza, Miranda and Jacob walked into an oval of 5 and Tali stood between Jacob and Prazza (`speaker-hidden`, severity 1 there as an authored formation). In the third play (`convo-...-075101`) Prazza's head was 0.59 m over his place at the judgement (the cutscene's end pose), so he counted as seated, the rank had two and was not found: the circle formed, Prazza stayed 2.9 m ahead behind Tali on the player's line to him (`speaker-hidden` severity 2) and the squad's bodies faced the owner (`face-off-you` 38-54 degrees, section 2.1's known reading). The same next-tick circle ran in every walk-up ("an audience facing Tali" kept, then walked). | a fork of ME1's rule: **fixed** |
| 5 | `procer_vixen_intro_d` from the reach start: `in-a-line` 3/3, `speaker-hidden` 2/3, `squad-behind` 3/3 | The route stands the player 1.5 m before Miranda, past the scene's door; the walk stops at the closed door 0.2 m from the point of interest, and the event's first action is fired (A there would fire the same chain at state 100). The opening is a walk-in (Shepard's mark 2.0 m). The formation through the player and Miranda (2.6 m across, in the doorway) gives Wilson a place in the hangar past the still-closed door: his `MoveToGoal` was refused at once (28 ms, "stalled 5.34 m from its place"), and he stayed where the put-back left him, 4.6-5.7 m behind the player (`squad-behind` 168-172 degrees at the opening; Jacob's 166 when the push had already walked the player 1.5 m on). Then the runner's pushes: 2.4 m forward past Miranda into the hangar (`in-a-line`, Jacob and Miranda seen from the player), then 4 m back past Jacob (`speaker-hidden`: Jacob between Miranda and the player at 30 s). From the set's start (A from 3 m back, 0.8 s push) the ring lies in the corridor and the walks arrive. | the runner's pushes (in-a-line, speaker-hidden); a ring place behind a closed door (squad-behind): **option** |
| 6 | `profre_veetor_door_d`, `squad-behind` (3 of 3) | Veetor talks through his locked door 13 m away; the clusters made a square through the player and him (13 m across), its places 6.5 m ahead inside the room. Jacob's and Miranda's walks (9.1 and 10.7 m) were refused at once by the AI (28 ms) and both stayed where they stood behind the player as he came to the door (133-177 degrees); the squad's own formation then counted them "already in it". | a ring place behind a closed door: **option** |

### 7.2 What was changed

1. **An authored formation kept is kept** (a plain bug: the sequels' fork of ME1's `CircleOn`). `game/SequelCircle.inc`: once
   `gCircle.authoredKept`, `StepCircle` moves nobody (no squad gathering, no circle; the squad counts as composed so the records'
   opening does not wait), and `GatherSquad` returns after the judgement. `[Cinematics] worldAuthoredHold` (1), `mevr convo circle
   authored on|off|auto`; logs as docs/systems/conversations-world.md says.
2. **The absent rule's sight range** (a plain bug: a clear line across a void is no sight of a person). The core's
   `cw::PresenceAtOpening(facts, absentUnits, sightUnits)`: an owner past `sightUnits` is out of sight whatever the trace says;
   the sequels pass `[Cinematics] worldAbsentSightM` (40 m, ME1's walk-in reach; 0 the trace alone), `mevr convo absentsight
   <m>|auto`. Unit-tested (`tests/ConversationWorldTests.cpp` `TestSetPieces`, the presence cases). ME1 keeps its own inline rule (it does not call it).
3. **The audit's not-drawn at a cut** (the audit's bug). `tools/scene_audit.py`: `person-not-drawn` and `body-not-drawn` skip a
   record whose `cut` counter changed since the record before; `tests/SceneAuditTests.py` both ways (at the cut: none; still
   undrawn in the next record: the finding).
4. **The option: the squad beside the player when its ring walk is refused** (`[Cinematics] worldSquadFallback`, 0; `mevr convo
   squad fallback on|off|auto`): a squadmate whose walk into the ring the AI ended at once (it walked under 1 m) walks once to its
   own side of ME1's relaxed formation beside the player (`cw::SquadFormation`, 1.7 m out, 0.5 m back, facing the owner), when the
   floor is there and the walls' line (`WayClear`, doors counted) is clear. It is new player-facing behaviour (ME1's own stalled
   walker stays where it got to), so it is off until the owner chooses.

**ME1 unchanged by its compiled code** (research/97's method, `tools/build.ps1 -Tree build-trilogy -Target MEVR-LE1-mod` with
main's four changed sources and with this lane's, the 252 objects compared by their non-debug sections, COMDAT-keyed, relocations
by symbol): 250 identical, `Mod.obj` by its `__DATE__`/`__TIME__` strings only, `core/vr/ConversationWorld.cpp.obj` by
`PresenceAtOpening`'s signature only (the two-argument function gone, the three-argument one there; ME1 never calls it);
`game/ConversationWorld.cpp.obj` identical. ME1's regression set was not run.

### 7.3 What was checked, and the plays still owed

No game was run by this lane: the run lock stayed with lane RUNS2's ME3 runs, and the coordinator then stopped game runs for the
owner's headset session. Checked: `mevr-tests` and the rest of ctest (build-trilogy and build-mono, 96 of 96 each), the audit's
change on lane RUNS1's own records (both `scene_audit.py` versions over the stretch's 52 ME2 record groups, the canary window's included: `noras_starter_h`'s
`person-not-drawn` 2 of 3 before, 0 of 3 after, its `face-off-you` unchanged; no other play's findings changed), ME1 by its objects
(7.2). Each fix's state against the brief's check (absent in 3 of 3 plays of its scene from the same start):

| Fix | 3 of 3 plays | The plays owed (lane FIX2's private stage scripts, in this order) |
|---|---|---|
| The audit's not-drawn at a cut (`noras_starter_h`) | **yes, offline**: RUNS1's 3 plays re-judged (0 of 3) | one reach play to see it in a fresh run (optional) |
| An authored formation kept is kept (Tali after the reintroduction) | **no** | `tools\sequel-conversation-audit.ps1 -Holder <you> -Game LE2 -NoPrep -Only LE2:profre_tali_intro_d` 3 times (the log's `squad: an authored formation is kept`, no `walks ... into the circle` after `authored formation: ... kept`; `speaker-hidden` against RUNS1's 3 of 3), then once with `mevr convo circle authored off` first (the A/B's before side) and `auto` after |
| The absent rule's sight range (`profre_illusive_d`) | **no** | `tools\scene-reach.ps1 -Holder <you> -Game LE2 -Scene profre_illusive_d -NoPrep` 3 times: `no place for the player ... a clear line but past the sight range` and the 3D screen (no first-person records), against RUNS1's 3 of 3 held in first person |
| The option `worldSquadFallback` (Veetor's door, Miranda from the reach start) | not a default (an option) | `mevr convo squad fallback on`, then `scene-reach.ps1 ... -Scene profre_veetor_door_d` and `-Scene procer_vixen_intro_d` twice each, `squad fallback auto` after: the numbers for the owner's choice |
| Miranda pressed from the closed door with A (the start question) | a reading, not a fix | the set's Miranda entry with `before` `mevr setloc 0 5040 -16896 1331` (0.5 m from the point of interest), twice |
| ME2's set and the canaries | owed | `sequel-conversation-audit.ps1 -Holder <you> -Game LE2 -NoPrep` once (the Tali entries change: no walks; the baseline's union may need the walk-up's squad as the scene leaves it), `tools\scene-audit-canaries.ps1 -Game LE2 -Holder <you> -NoPrep` |

ME3 shares the authored hold, the sight range and the fallback option (the same module); its set was not run either.

### 7.4 The options for the owner (counts from lane RUNS1's 39 ME2 plays)

1. **The squad beside the player when its ring walk is refused** (`worldSquadFallback`, built, off): the `squad-behind` of
   `profre_veetor_door_d` (3 of 3) and of `procer_vixen_intro_d` from the reach start (3 of 3) come from walks the AI refused at
   once. (a) on by default (ME1's own pre-ring squad place, used only when the ring's is out of reach); (b) keep off (ME1's rule: a
   stalled walker stays where it got to; the squad behind the player at a door).
2. **A ring through an owner far off** (not built): the clusters made Veetor's square 13 m across through a locked door. (a) keep;
   (b) past the talking range (3.5-6 m) or with a door between, form ME1's plain circle round the player toward the owner instead.
3. **The runner's pushes** (lane RUNS2's tools, not changed here): rows 2, 5 (in-a-line, speaker-hidden) and 3b come from the reach
   runner's 3 s pushes forward and back (the player walking 4 m off, past the owner or behind a pair). (a) the reach runner pushes
   as the set does (0.8 s); (b) the audit excuses the composition rules while the player stands more than 1.5 m from where the
   scene composed him (his own walk, as `turnedDeg` excuses his own turns); (c) both.
4. **The reach start for an unnamed owner** (`noras_starter_h`: the route had no owner, stood the player behind Thane's chair facing
   away): lane RUNS2's routes; a face toward the event's originator would match a player who uses Thane.
5. **Authored poses kept** (no change proposed): Wilson bent over his console, Thane seated; the brief's rule keeps them.
6. **ME1's body re-face on the sequels** (a gap found here, not a cause of these faults): ME1 turns a body past 80 degrees to the
   player within 4 m for a second (`worldTurn`, `cw::MayReface`); the sequels never re-face. Porting it is T49 work for its own lane.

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
- 21:00-21:15 (lane CIRC1): the cause read from the three runs' logs and records (section 6.1); `cw::InTheWay`,
  `cw::AsideCandidates`, the walk on in `game/SequelCircle.inc`, `TestClearOfWay`; ME1's 252 objects compared with main's.
- 21:20-22:05: stretch `20261128-212014-414-LE2-circ1` (section 6.3): five guarded runs of Miranda's entry, two off, the canary both
  ways, the rest of the set; restored (`finish.ps1`).
- 2026-11-29 (lane FIX2, section 7): RUNS1's stretch read fault by fault (records, log, routes); the authored hold, the absent
  rule's sight range, the audit's cut record, the squad's beside fallback (option); ME1's objects compared; no game run (the lock
  was RUNS2's, then game runs stopped for the owner's headset session): the plays are 7.3's list.
