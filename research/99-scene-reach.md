<!-- SPDX-License-Identifier: MIT -->
# Any scene on demand: routes from the game files, started the way a player reaches them (lane REACH1, 2026-11-28)

**Why.** docs/scene-confidence-plan.md step 1 (the owner, 2026-11-28: "Yes, start both lanes and be sure to document the approach
and commit that"): one command that starts any scene the scene ledger lists (research/98), on ME2 or ME3, the way a player would
reach it, with no hand-made save; a sample of every kind started by the command alone, including a held conversation with a black
screen, a moving ride, a seat and a walk-and-talk. Identifiers, places and counts only: no game text. Everything the tools write is
game data (`scratch\scene-reach\<game>` until 2026-12-11; since then the scene tools' durable home
`%LOCALAPPDATA%\MEVR\scene-data\<game>\reach`, tools/scene_data.py, after a drive cleanup took scratch's copy: steps 1 and 2 below
are `python -I tools/scene_data.py rebuild`).

**Read first:** research/98 (the ledger, the census's kinds and holds), research/96 and research/97 (the fixtures, `mevr instances`,
`activate`, `setloc`, `fire:` starts), research/81 section 9 (the scanner's `--nav-graph`), the skills `sequel-run` and
`first-person-scene-audit` (section 01 is this note's procedure in short).

## 1. The approach, and the choices made

| Question | Choice | Why |
|---|---|---|
| One tool or an extension of the audit? | A new pair, `tools/scene-reach.py` (offline: the routes) and `tools/scene-reach.ps1` (the run), which reuse the sequels' runner (`prep`, `launch`, `load`, `finish`), `conversation-walk.ps1` (the scene played with the records and the walk check) and the ledger's census (`tools/scene-ledger.py`'s `sequel_census`) | the regression sets (`tools/sequel-conversation-audit.ps1`) are hand-made routes for a few scenes; a ledger row needs its route generated. The audit's entries can name a route's lines the same way (`walk:`, `face:`, `a`) |
| How is the level reached? | the arrival that brings the start's package: a save of the machine's with the package visible (the save's own streaming record, `tools/le2-save.py` / `le3-save.py info`), a fixture (`lazarus-fixture.py`'s rooms), a ride from a save's open wheel (`mevr convo pick n`), else `open <BioP_>` from a career's save (the game's own load), learned after each run (`mevr stream chunks`, `arrivals-seen.json`) | no hand-made save; never `streamlevelin` or `mevr stream touch`; a ride's and an `open`'s streaming is the game's, so it is measured, not guessed |
| Where does the player come from? | after the arrival, the nav graph's way from where he stands when it is 40 m or less (no teleport at all); else `mevr setloc` to a drawn node 6-20 m up the floor from the stand point, a door marker first (research/81 section 9's `--nav-graph --with-nodes`: the floor's specs, one-way drops honoured); then the stick (steer-common's `Walk-To`, short pushes) along the thinned way to the stand point, and the view turned to the thing | the owner's "the nav graph's path from the level's entry or a door to the use spot"; the walk crosses the level's own triggers as a player's does. A level with no navigation there (ME3's Citadel, the Normandy's decks): a straight 6 m line before the thing, on the side the owner faces |
| How is it started? | `use` (the start's event is `SeqEvent_Used`, `BioSeqEvt_OnPlayerActivate` or `SFXSeqEvt_SFXDoorInteraction` with its originator's place): A at it, 1.2 m from a thing, 1.5 m from a pawn; `touch` (`SeqEvent_Touch`, `SFXSeqEvt_Touch`): the walk ends in the trigger and nothing is pressed (`idle`); else `fire`: the level's script from the event's first action (`mevr instances Engine.SequenceOp <package>.<path>`, `mevr activate 0 <its input>`), then the start action itself. Each is tried in turn until the module's `conversation N (...) begins` line (10 s each); `-NoFallback` keeps only the player's own | the player's way first; the fire of the event's first action runs what the level runs before the start (a gate, the owner made visible, a preload), which firing the start alone skipped in research/97 (`proear_anderson_debris_m`) |
| What counts as started? | the conversation the route names began (`reach.json`'s `rightScene`); its mode (in the world, or the 3D screen by the module's rule) is recorded beside it | the question is the reach; whether the module holds it is the module's rule (the presence and acted-on tables, a load) |

## 2. The commands (numbered steps)

1. The scans (research/98 section 2: the plain scans of the base game and each DLC, the doors' class dump) in
   `scratch\scn1\<game>` and `scratch\scn1\<game>-doors.txt` of the checkout you run from (copy them into a worktree's `scratch`).
2. The routes, offline (no game; 5 min the first time a game's nav graphs are scanned, `--scanner` the private build of
   `tools/conversation-scan` the skill `game-data-census` makes; 10 s after):
   ```powershell
   python -I tools/scene-reach.py routes --game LE2 --scanner <private>\conversation-scan.exe
   python -I tools/scene-reach.py sample --game LE2 --per 2          # candidates per kind and per hold
   python -I tools/scene-reach.py route --game LE2 --scene <key>      # one route (JSON): what the runner will do
   ```
3. The game (one run at a time): `tools\le2-halcyon-run\run-lock.ps1 -Take -Wait -Holder <you>` in the background, then a stretch
   (`prep.ps1 -Holder <you>`, `launch.ps1 -Holder <you>`; ME3 `-Game LE3 -RendererPreview` on both), or let the runner open one.
4. For ME3 (rides and `open`): learn what each arrival streams once, then the routes again:
   `tools\scene-reach.ps1 -Holder <you> -Game LE3 -NoPrep -Learn -Open BioP_ProEar`, `python -I tools/scene-reach.py routes --game LE3`.
5. The scenes: `tools\scene-reach.ps1 -Holder <you> -Game LE2 -NoPrep -Seconds 30 -Scene <key>,<key>,...` (each: the arrival, the
   chunks, the walk, the start, the scene played with the records and the walk check). `-NoFallback` counts only the player's own start.
6. The counts: `python -I tools/scene-reach.py tally --game LE2`; each run's folder (`conversation-walk-reach-<time>` in the
   stretch's session folder) holds `reach.json`, `steer.txt` (the walk push by push), `walk.txt` and `findings.txt`.
7. Close the stretch: `tools\le2-halcyon-run\finish.ps1 -Holder <you>` (restored hash for hash).

## 3. What the routes say, offline (2026-11-28, this machine's saves)

| | ME2 (407 shown in the world) | ME3 (479) |
|---|---|---|
| reach `visible` (a save or fixture draws the start's package) / `loaded` | 18 / 3 (after one `open` was learned: 16 before) | 10 / 5 before the rides were learned |
| reach `open` only (the map's own load from a career's save) | 325 | 444 |
| refused (a romance or relationship scene or level) / no start in the scans | 40 / 21 | 12 / 8 |
| method `use` / `touch` / `fire` | 159 / 13 / 174 | 104 / 15 / 344 |
| a nav-graph walk / a straight line (no navigation there: the Normandy, ME3's Citadel) | 217 / 110 | 127 / 319 |

The machine's saves (ME2: Lazarus' six fixtures, Freedom's Progress, the Normandy; ME3: the Citadel's docks, the Normandy) draw
few scenes' packages by themselves; most rows need the map's own `open`, whose plot is the late career's.

## 4. ME2: the sampled runs (fake headset, stretch `20261128-234656-167-LE2-reach1-le2`, restored with 0 differences)

`tools\scene-reach.ps1 -Holder REACH1 -Game LE2 -NoPrep -Seconds 30 -Scene ...` (and `-Seconds 120` once), 18 scenes, 20 runs:

| Scene (kind; holds) | Arrival | Started? | By | Notes |
|---|---|---|---|---|
| `procer_wilson_intro_d` (framed; wheel, trigger) | lazarus-82 fixture | **yes**, in the world | the event's first action | the walk stopped at the control room's closed door (A at it did nothing); A from there found nothing to use; the fired event began it |
| `procer_vixen_intro_d` (stage; ride, black, wheel: the census's "ride" is the scene's own door sliding) | lazarus-100 fixture | **yes**, in the world | the event's first action | the walk check's stick walked 6.58 m during it (0.00 m with the wheel up) |
| `procer_vixen_shuttle_d` (framed; **seat, black**, wheel) | lazarus-100 | **yes**, in the world, twice | the start | **seated** held the stick every push (`held: seated 9.0 s`, 0.00 m walked); the 120 s run played to its end, which goes to the game's black (`BlackScreen` panel, the conversation's end) and the shuttle's movie |
| `profre_veetor_door_d` (framed; **black**, wheel, trigger) | freedom-veetor fixture | **yes**, in the world | **A** at the door, after the walk up (one of its three legs stopped short) | the player's own start |
| `procer_illusive_intro_d` (framed; wheel) | lazarus-120 fixture | **yes**, but **on the 3D screen** (corrected 2026-11-29, lane RUNS2: the begin line said "shown in the world"; the presence rules at the opening sent it to the 3D screen a moment later, its owner 284 m away) | the event's first action | a touch start: the walk into its trigger fired nothing (the level's script waited on another state) |
| `normw_starter_h`, `norgt_starter_h` (stage) | the Normandy save | **yes**, in the world | the start; the event's first action | straight-line walks (no navigation on the Normandy) |
| `nor_cook_d` (stage) | the Normandy | no: approach-blocked | | the straight line ran into the galley; A found nothing; the fired start did nothing |
| `procer_leading_briefing_d`, `procer_vixen_briefing_d` (stage) | lazarus-120 | no: not-started | | the briefing room's exit script is gated (the fixture's known stop: three spent power ranks) |
| `procer_leading_intro_d` (walks) | lazarus-65 | no: not-started | | the fixture's level state (65) is past its scene's (60) |
| `norgr_starter_h` (walks), `norvx_starter_h` (stage; seat) | the Normandy | no: not-streamed | | their decks are loaded, not drawn, from where the save stands: the elevator between decks is a scripted move the runner doesn't drive |
| `citasl_warnings_h` (free) | `open BioP_CitAsL` | no: another scene began (the level's own introduction when A met its first person), then approach-blocked | | the `open` itself worked: the map drew and streamed (learned) |
| `ptymtl_carride_d` (framed; **ride**, pace), `omghub_newbartender_d`, `cithub_barkeep_d` (`open` of their maps) | `open` | no: approach-blocked, nothing fired began them | | the maps loaded by the game's own `open`; the late career's plot and an `open` that skips the hub's arrival script leave their starts dead |
| `nor_ai_tour_observ_d` (free) | | no-route | | its start names no place (a remote event) |

**ME2's counts per kind** (a scene counts once, its last run): framed 4 of 6 started (3 first person, 1 on the 3D screen), stage
3 of 8, free 0 of 2, walks 0 of 2; by hold: black 3 of 4, seat 1 of 2, ride 1 of 2 (the door-slide one; the car ride not), pace 0
of 1. **7 of 18 started, 6 held first person** (corrected 2026-11-29: `procer_illusive_intro_d` went to the 3D screen after its
begin line; the runner read the begin line only, section 9); 1 by A, 4 by the event's first action, 2 by the start. A walk-and-talk where Shepard walks continuously: **none on a map this machine
reaches** (the census's two, `arvintro_email_c` and `endgm2_huddle_03a_d`, are on the Normandy's DLC deck and the last mission).
The game autosaves into the career when an `open` loads a hub (John_12's AutoSave became the Citadel's): `finish.ps1` put it back.

## 5. ME3: the sampled runs (fake headset, stretch `...-LE3-reach1-le3`, `-RendererPreview`, restored by `finish.ps1`)

First `tools\scene-reach.ps1 -Holder REACH1 -Game LE3 -NoPrep -Learn -Open BioP_ProEar` (Save_0090 with each of the docking
officer's four rides, and the prologue's `open` from Save_0031): the four rides draw 11-18 packages each (the Presidium, the
Underbelly, the Embassies, the Wards), the prologue's `open` 5 (its start only). Then 17 scenes, 19 runs (`-Seconds 30` and `40`):

| Scene (kind; holds) | Arrival | Started? | By | Notes |
|---|---|---|---|---|
| `cithub_avina_camps_d` (framed; wheel) | ride 1 | **yes**, in the world | **A** | a straight walk (no navigation on the Citadel) |
| `citprs_samara_d` (framed) | ride 2 | **yes**, but **on the 3D screen** (corrected 2026-11-29: the presence rules at the opening, after the begin line) | the event's first action | A from the walk's end found nothing to use |
| `citwrd_aria2_oraka_d` (framed; seat in some lines) | Save_0090 first: **not-streamed** (the save's record says the Presidium is drawn; loaded, it is not); then ride 0 | **yes**, in the world | the start | this play's branch never seated him (as research/97's) |
| `citdoc_vengeance_sommers_d` (stage; pace, trigger) | ride 0 | **yes**, in the world | the event's first action | the scene's asks jump per line (research/97 section 3 item 3) |
| `citwrd_rp1_aria_d` (stage; **seat**, trigger) | ride 3 | **yes**, in the world | the event's first action | **seated** held the stick (`held: seated 5.7 s`, 0.00 m) |
| `citprs_kidnapped_d` (framed; **black**, pace, far) | ride 2 | **yes**, in the world | the event's first action (a teleport) | **the scene's own black screen** (`BioSeqAct_BlackScreen_3`) at its start, `under the game's fade to black the scene wants Shepard 9.07 m away: the player goes with him under a dip`; **seated** held the stick; the circle followed the scene's walk 1.61 m (`player.walk.followedM`) |
| `citprs_wounded_batarian_d` (framed; black, pace, far, trigger) | ride 1 | **yes**, in the world | the event's first action | a touch start whose walk-in fired nothing; the scene's asks jump (476 m summed, no follow) |
| `citprs_batmil_sadbat_d` (framed; pace) | ride 1 | **yes**, but **on the 3D screen** (corrected 2026-11-29: the presence rules at the opening, after the begin line) | the start | |
| `norhen_lia_char_moment_m` (framed; seat, black, pace), `nor_comm_open_cerjcb_d` (stage) | the Normandy saves | no: not-started | | the career's plot is past them (their starts' gates and plot checks) |
| `norkro_summit_prelude_m` (framed; black, pace, far) | the Normandy | no: approach-blocked, nothing fired began it | | the galaxy map's own event (a pick on the map) is its start |
| `nor_joker_bridge_d` (walks) | the Normandy | no: approach-blocked | | the straight 50 m walk from the CIC to the bridge stopped at once (the galaxy map's platform between) |
| `norkro_summit_m` (framed; **ride**, black, pace), `n7_noveria_hackett_norm_v` (remote) | `open BioP_Nor` | no: not-streamed | | their packages stream by plot (the war room's summit, a call): not loaded on the deck the load draws |
| **`proear_anderson_debris_m`** (framed; pace, far: the named walk-and-talk) | `open BioP_ProEar` | **no: not-streamed** | | `BioD_ProEar_210Child` is not loaded after the prologue's `open` (5 packages drawn, the prologue's start); it streams only as the prologue is played up to it, and the machine has no save inside the prologue |
| `citprs_kaid_talk1_d` (free), `nor_adams_quest_d` (free) | `open BioP_CitHub`; the Normandy | no: not-streamed; no-route | | |

**ME3's counts per kind** (a scene once, its last run): framed 6 of 10 started (4 first person, 2 on the 3D screen), stage 2 of 3,
walks 0 of 1, free 0 of 2, remote 0 of 1; by hold: seat 2 of 3, black 2 of 5, pace 4 of 8 (3 first person), far 2 of 4, ride 0 of
1. **8 of 17 started, 6 held first person** (corrected 2026-11-29: `citprs_samara_d` and `citprs_batmil_sadbat_d` went to the 3D
screen after their begin lines); 1 by A, the rest by the level's script from the event's first action (5) or the start (2) after A
or the trigger found nothing.

## 6. The failure classes (why a route doesn't start its scene)

| Class (`outcome`) | What it is | Seen on | What would move it |
|---|---|---|---|
| `not-streamed` | the start's package is loaded but not drawn (or not loaded) after the arrival, and no drawn floor leads there within the walk's reach: the runner never teleports into a level that isn't drawn (a pawn falls through it) | ME2's Normandy decks (the elevator between them), ME3's prologue past its opening | a save or fixture standing in that part (ME2's Lazarus fixtures are the model: `lazarus-fixture.py` writes the room's streaming record into a copy), or driving the level's own move between parts (the Normandy's elevator is a scripted use) |
| `not-started` | the arrival and the walk were right, and neither A, the trigger, the event's first action nor the start began it: the level's state is past it or not yet at it (a gate, a plot check, the owner not spawned) | Lazarus' briefing room (its known gate), Jacob's intro from a later fixture | a fixture at the scene's own level state (`lazarus-fixture.py --state`), or a save from before the scene |
| `approach-blocked` | the walk stopped short (a closed door A did not open, a straight line into a wall where the level has no navigation) and nothing fired began it | the Normandy's galley, the hubs loaded by `open` | the nav graph where there is none (ME3's Citadel, the Normandy have none: research/81 9.3), doors the script opens |
| `other-scene` | another conversation began first (A found another person; the level's own introduction played on arrival) | ME2's Citadel after `open` | stand nearer the owner; the run's record still names what began |
| `no-route` | the start names no place (no originator, owner or stage), or no start was scanned | ME2 `nor_ai_tour_observ_d` | the scanner's `via` through remote events (the event a remote event's source is fired by) |
| `refused` | a romance or relationship scene or level (the standing rule) | 40 on ME2, 27 on ME3 | never |

## 7. ME1 (optional in this step): what it would need

Not built. Every part has an ME1 counterpart already, so it is wiring, not research:
1. **The rows:** `tools/scene-ledger.py`'s `me1_census` (ME1's sorter) instead of `sequel_census`; ME1's starts carry the same
   `via` (event, originator, first action) from the scanner's ME1 mode.
2. **The arrivals:** ME1's saves read by `tools/le1-save.py` (its map and place) and the save dictionary
   (`tools/save-dictionary.py`, `%LOCALAPPDATA%\MEVR\save-dictionary-list-<career>.json`: every save's map and plot), which is
   richer than the sequels' machine (ME1 has the validation careers John00 and John02 with a save per scene of the regression set).
3. **The walk:** `--nav-graph` reads ME2 and ME3 today (research/81 section 9); ME1's packages hold the same UE3 classes
   (`PathNode`, `ReachSpec`, `CoverLink`, ME1's `BioDoorMarker` for the doors), so the reader would take ME1 with ME1's class names
   and DLC layout. Until then ME1 walks the straight line.
4. **The run:** `tools/fake-headset-session.ps1` and `tools/conversation-from-save.ps1` (ME1's load and its `-Action <start>
   -Class BioSeqAct_StartConversation` fire) in place of the sequels' runner; steer-common's `Walk-To` already reads ME1's place
   (`mevr loc`). ME1 has no `mevr instances`/`setloc` pair (sequel verbs): the walk's first point would be written into a copy
   of the save (`tools/le1-save.py`, as qa-combos' ME1 `place` does), or a teleport word added for ME1.
5. **Started:** ME1's module logs its own begin line (`convo: conversation N began: <name> (...); shown ...`), read the same way.

## 8. The step's check: the named targets, and the rate

| Target | ME2 | ME3 |
|---|---|---|
| a held conversation with a black screen | **yes**: `procer_vixen_shuttle_d` (seated throughout, played 120 s to its end, which is the game's black into the shuttle's movie); `profre_veetor_door_d` and `procer_vixen_intro_d` hold black lines (census) but their black was not reached in 30 s | **yes**: `citprs_kidnapped_d` (its own `BioSeqAct_BlackScreen` at the start, the black move of 9.07 m under a dip) |
| a moving ride | **no**: the only one started is the census's door slide (`procer_vixen_intro_d`'s scene door); the car ride (`ptymtl_carride_d`, by `open`) did not start | **no**: `norkro_summit_m` not streamed by the Normandy's `open`; no ride on a map the machine reaches |
| a seat | **yes**: `procer_vixen_shuttle_d` (`held: seated`, 0.00 m walked) | **yes**: `citwrd_rp1_aria_d`, `citprs_kidnapped_d` (`held: seated`) |
| a walk-and-talk, Shepard walking continuously | **none reachable** (the two in the census are on the last mission and a DLC deck) | **no** for the named `proear_anderson_debris_m` (not-streamed: the prologue is reached only by playing it); `citprs_kidnapped_d`'s circle followed the scene's move 1.61 m, the nearest seen |

**The rate per game** (a scene counted once, its last run): **ME2 7 of 18 started, ME3 8 of 17**; **held first person: ME2 6, ME3
6** (corrected 2026-11-29, lane RUNS2: three started scenes, ME2's `procer_illusive_intro_d` and ME3's `citprs_samara_d` and
`citprs_batmil_sadbat_d`, were counted "in the world" from their begin lines, and the presence rules at the opening sent each to the 3D
screen a moment later; `python -I tools/scene-reach.py modes --game <game> --sessions <stretch>` judges a stretch's runs again from its
log). By kind: ME2 framed 4/6 (3 first person), stage 3/8, free 0/2, walks 0/2; ME3 framed 6/10 (4 first person), stage 2/3, walks
0/1, free 0/2, remote 0/1. By how: of the 15 started, 2 by A (the player's own use), 9 by the event's first action, 4 by the start action (after A or
the trigger found nothing). Of the 20 not started: approach-blocked 7 (ME2 5, four of them `open` hubs; ME3 2), not-streamed 6 (ME2 2,
ME3 4), not-started 5 (ME2 3, ME3 2), no-route 2, other-scene 0 as a last run (1 earlier run).

**Read:** the arrival is the step that decides (every scene whose package was drawn and whose plot allowed it started, most by the
script fired the way the level fires it); the player's own A started few, because a straight walk where the level has no
navigation (the Normandy, ME3's Citadel) or a closed door leaves him short of the reach the game's use needs, and because A uses
what the head looks at (a squadmate, a panel) first. The plot is the other half: the machine's careers are late (ME2's ends the
game, ME3's Citadel visit is mid-game), so most hub scenes' starts are dead in them. **Only the game can say whether a fired
start is the scene a player meets** (a fire skips what led to the event: research/97's Anderson); the record says which start
began it (`by`), so a later pass can count A only (`-NoFallback`).

## 9. Verified, and not

- **Verified** (the fake headset, the runs above, both stretches restored with 0 differences, the owner's installed build
  0.5.0+dc13cb779c unchanged on all three games): the routes for every ledger row of ME2 and ME3; the arrivals by save, fixture,
  ride and `open`; the nav graph's walk from where the arrival left the player (Lazarus: no teleport); the A press; the fire chain;
  the begin detection; the holds (seated, the black move, the wheel) in the walk lines; the records from above for each started scene.
- **Corrected (2026-11-29, lane RUNS2):** `conversation-walk.ps1` wrote `reach.json`'s mode from the module's begin line, which says
  "shown in the world" before the presence rules at the opening run; it now reads the scene's final mode (the `conversation N: ...:
  on the 3D screen` line after the begin, `tools/scene-reach.py mode`), keeps the begin's as `modeAtBegin`, and `tally` counts first
  person apart. Three of the 15 started scenes above were on the 3D screen (sections 4, 5 and 8 corrected).
- **Not verified:** a ride held in the world (none reached); a continuous walk-and-talk held (none reached); the black hold of a
  black line inside ME2's Veetor and Miranda scenes (the 30 s window ended first); `-NoFallback`'s count (every run used the
  fallbacks); ME1 (section 7); the walk through a door that opens on A (one try, the door stayed shut: a state-locked door).
- **Unit-tested** (ctest `mevr-scene-reach`, synthetic records): the walk up from a door marker, one-way drops, thinning, the start
  ranking, the fires, the arrival ranking (measured before recorded), the romance refusal, the straight walk's stand point.

## ME3's gameplay fixture (2026-11-29, lane STEREO2)

The docking ride from Save_0090 cost every ME3 run its first minutes, and a load that met its wheel without a pick never
reached gameplay (the owner watched one wait). Since 2026-11-29 the arrivals file has `citadel-gameplay`: a save written with
`mevr save 990` (ME3 now has the verb) after the ride, Shepard on foot in BioP_CitHub, game mode 0. The file is
`%LOCALAPPDATA%\MEVR\beta-fixtures\ME3\citadel-gameplay.pcsav` (game data, never committed); a run copies it into
`John_12_Vanguard_021024_46e6e39\Save_0990.pcsav` (the runner's slot), and restore moves the copy aside. `scene-reach.ps1`
ranks it with the other arrivals (`Arrival-Save`), and any runner check loads it with `load.ps1 -Fixture citadel-gameplay`.
On another machine the arrival is skipped (no file), as the LE2 fixtures are.

## Log

- 2026-11-28 23:00-23:45 (lane REACH1): `tools/scene-reach.py`, the arrivals file, conversation-walk.ps1's starts and walk lines,
  `tools/scene-reach.ps1`, the tests; the nav graphs of ME2's and ME3's maps scanned into scratch.
- 23:46-00:45: stretch `20261128-234656-167-LE2-reach1-le2`: 18 ME2 scenes, 20 runs; the walk's fixes in the run (faced and locked
  heading, a door's A, the rest skipped once stuck, `faceat:`); restored, 0 differences.
- 00:42-01:45: the run lock held by lane RULES1 (waited for).
- 01:46-02:45: stretch `...-LE3-reach1-le3`: the arrivals learned, 17 ME3 scenes, 19 runs; the measured arrival ranking and the
  straight walk from here in the run; restored, 0 differences.
- 2026-11-29 (lane RUNS2): the final mode read after the begin line; REACH1's and RUNS1's runs judged again from their stretches'
  logs: three started scenes were on the 3D screen (sections 4, 5, 8, 9).
