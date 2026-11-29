<!-- SPDX-License-Identifier: MIT -->
# ME3's first-person scenes audited, and walking in them (lane AUD3, 2026-11-28)

**Why.** The owner, 2026-11-28: "get the sequels to feel as much like me1 for most/all interactions", and on walking: "I know
we have a previous rule where we don't allow Shepard to walk, and I think I actually may want to go back on that rule where
Shepard should be able to walk, but we just limit his walking speed. And then we have just that max circle, so in some
instances we can't walk at all. I think the only times is where it would be imperative that he shouldn't be able to walk or if,
of course, if he's seated then he can't move." Also: "when I think about Mass Effect 3, it's much more dynamic with things like
walking." This is ME1's first-person scene audit (the skill `first-person-scene-audit`, research/69's audit items) done for ME3,
on the sequels' one module `game/SequelConversationWorld` (ME1's shared rules in `core/vr/ConversationWorld`), plus the
walking question as data, a rule behind a switch, and options. Lane AUD2 does the same for ME2 (research/96) and owns the
start-position question; this note counts ME3's cases of its shape (section 1.4). Identifiers and counts only: no game text.

**Read first:** research/le2-conversations-in-world.md (sections 6-18: what lanes FPC2-FPC10 built and saw on the sequels),
research/le3-conversations-in-world.md (ME3's runtime against ME1's), research/59 "Walking during conversations", research/69.

## 0. What changed, in one place

| What | Where | Default |
|---|---|---|
| The census: ME1's kinds and verdicts on a sequel, what holds the player still | `tools/sequel-scene-census.py --game LE2\|LE3` (ctest `mevr-sequel-scene-census`); the scanner's `seatPoses` and the start's `blackOut`/`fadeIn` | offline tool |
| ME1's walk guard on the sequels: the floor (a 60-unit drop or rise refused), walls, a level trigger's edge, the squad and the owner kept clear, the seat in moments, people near in moments | `game/SequelWalk.inc` (`GuardStep`, `WalkConversationTick`, `WalkMomentTick`) | on (ME1's rule); `mevr convo walkguard off` is the old walk |
| ME1's walking keys read on the sequels (were constants) | `RefreshSettings`: `worldMove`, `worldMoveLeashM`, `worldMoveSpeedMS`, `worldMoveClearM`, `worldMoveTriggers` | ME1's defaults (1, 4, 1.4, 0.7), but `worldMoveTriggers` **2** on the sequels (section 4) |
| The walk's triggers by the level's script | `worldMoveTriggers 2`, `mevr convo walktriggers all\|script\|off\|auto` | 2 on the sequels, ME1 keeps 1 |
| People kept clear of the drawn eyes; a lift's floor is a floor; the seat waits while the stick walks; moments' records named by their matinee | `game/SequelWalk.inc`, `game/SequelConversationWorld.cpp` (`StepSeatTick`, `WriteStance`) | on |
| When the stick walks: one core function; since lane WALK1 (2026-11-28) the owner's answers of 5.6 as the sequels' one rule | core `cw::DecideWalk(latch, facts)` (`cw::StickWalks`, then the seat, the black, a ride, a scene action), `cw::FollowSceneWalk` (always follows) | the rule; no switch (the wheel-up walk built here behind one was rejected on 2026-11-28 and removed) |
| What the player met, measured | `WalkStats` per scene: the end line `conversation world: walk: ...`, the records' `player.walk`, `mevr convo walking` | always |
| The A/B runner | `tools/le2-halcyon-run/conversation-walk.ps1` (the test stick `mevr convo walk x y s`, ME1's word) | - |
| ME3's regression set | `tools/conversation-audit-set-le3.json`, baseline `tools/conversation-audit-baseline-le3.json` | - |

## 1. The census (offline, no game)

### 1.1 How it was made

```powershell
dotnet build tools/conversation-scan/ConversationScan.csproj -c Release -o <private-build> -p:LexDir=<lex> -p:BaseIntermediateOutputPath=<private-obj>
<private-build>\conversation-scan.exe "<ME3>\BioGame\CookedPCConsole" scratch\aud3\le3\base.jsonl --game LE3
# and each DLC's CookedPCConsole into its own file (scratch\aud3\scan-le3.sh)
python -I tools/sequel-scene-census.py --game LE3 scratch\aud3\le3\*.jsonl [--list <kind|verdict|hold>] [--json out.json]
```

2,365 base packages and 1,421 DLC packages, 0 failures. The sorter's rules are in its docstring: ME1's `kind` and `verdict`
(tools/conversation-scan.py) unchanged, with three sequel readings (ambient = every starting entry ambient; a video call `_v` is
remote; "walks" needs a move over 1.5 m in a line, since the sequels key every actor with one-key placement tracks).

### 1.2 Counts

| | count |
|---|---|
| conversations (base and DLC, by name) | 2,240 |
| played in the conversation mode | 843 |
| ambient (barks) | 1,397 |

ME1's kinds and verdicts over the 843:

| ME1's kind | count | ME1's verdict would be | the sequels' verdict (presence and acted-on tables) |
|---|---|---|---|
| framed | 565 | screen | world 428, acted on 134, no place 3 |
| free | 160 | world | no place 156, world 4 |
| stage | 89 | world (10 check: wide) | world 85, acted on 2, no place 2 |
| remote | 16 | world | no place 9, world 5, acted on 2 |
| walks | 13 | check | world 13 |
| **all** | 843 | screen 576, check 10, world 257 | **world 535, acted on 138, no place 170** |

ME1's camera-share criterion would send 68% of ME3's conversations to the 3D screen (research/le3-conversations-in-world.md 5.1
measured 79% on another count); the sequels decide by presence and contact instead, so 535 (63%) are held in first person by
the module, 308 go to the 3D screen by the generated tables, before the run-time rules (the load rule, the presence rules at
the opening, remote shots in moments).

### 1.3 What holds the player still, over the 535 shown in the world

| class | conversations | what it is in the data | today's walk | under the owner's direction |
|---|---|---|---|---|
| wheel | 522 | a standard reply anywhere | the stick is the wheel's while it is up | walks, capped |
| seat | 38 | a sitting pose on the player's gesture track | held (the seat) | held (the owner's exception) |
| ride | 41 | a shuttle, car, lift, tram or door group moves over 1.5 m in a line | carried (RideBase), the stick walks | held while the base moves |
| black | 122 | a black-screen track in a line, or the start out of black | the stick walks (the game's black moves the player) | held under the black and 1.5 s after |
| action | 3 | a line in the scene actions' table | the stick walks | held while the action has his hands |
| pace | 167 | the game walks Shepard over 1.5 m in a line | his walk withheld; the circle stays where the conversation began | the circle follows the scene's walk |
| far | 101 | ... a line walks him past 4 m | **the player can't follow** (the circle's edge) | followed |
| trigger | 127 | a placed trigger within 7 m of the stage, in the start's own package (a floor: the hubs' streaming volumes live in other packages, and the game found 17-21 within the circle in each hub scene played) | no guard on the sequels until now: a walk fired the level's touch | refused at the edge of a trigger the level's script listens to (section 4) |

- 174 conversations have at least one imperative class (seat, ride, black, action); 361 never do, 82 of them walk-and-talks.
- The walk-and-talks: the longest line walks him 5.7 m (median); within 4 m 67, 4-8 m 42, past 8 m 58; 136 with his walking
  gesture in the same line (a walk he is shown doing), 31 without (a place for a shot); 287 more walk him by a gesture alone
  (root motion, no move track: the pin undoes it).
- Also in the world: someone else seated 111, someone else's walking gesture 414, a near-clip track 4.
- **Moments** (level matinees, not a conversation's lines, that move Shepard over 1.5 m): 132; with a director 111, a black or a
  fade 21, over 4 m 114. Level matinees that seat him: 39.

### 1.4 Start positions (lane AUD2's question, ME3's count)

44 conversation starts have a `SeqAct_Teleport` in the script that leads to them (the scene puts Shepard on a mark first), 4 start
from an event at a door; none both; one teleport lands more than 4 m from the event's originator (where the player stands when
the script runs). The shape "a mark the player reaches only through a door, gate or wall" is rare on ME3 by this measure; the
run-time view is the records' `walls` (not written by the sequels yet).

## 2. The walk on the sequels before this lane, against ME1's (the code)

ME1's walk (research/59 "Walking during conversations", research/69 items 5, 38, 39, 42, 43; `game/ConversationWorld.cpp`
`MovePlayer`) and the sequels' (`game/SequelConversationWorld.cpp`, lanes FPC to FPC10), rule by rule:

| ME1's rule | ME1 | the sequels until research/97 |
|---|---|---|
| when: the wheel down only, latched after a pick (`cw::StickWalks`) | yes | yes |
| never out of a seat (`PlayerSeated`, `SeatHoldsStick`) | yes, conversations and moments | conversations only; **a moment's view walked out of a seat** |
| a stick through a cut walks only once let go (2026-11-13) | yes | **no** |
| the circle `worldMoveLeashM` 4 m round where it began; a walk-in's round its mark; a moment's round Shepard's track place | yes | conversations round where it began; moments round his pawn |
| the keys `worldMove`, `worldMoveLeashM`, `worldMoveSpeedMS`, `worldMoveClearM`, `worldMoveTriggers` | read | **constants** (4, 1.4, 0.7; no trigger key) |
| not through people: the conversation's, the squad, the owner (`cw::KeepClear`) | yes; in moments the people shown within 4 m and their heads | **the conversation's speakers only; nobody in moments** |
| on the floor: `Actor.Trace` 1 m above to 3 m below, a 60-unit drop or rise refused | yes | **no** (the pin kept its height) |
| not through walls (`LineOfSight`) | yes | **no** |
| never across a trigger's edge (`worldMoveTriggers`, `Actor.PointCheckComponent`) | yes, in conversations | **no: the pin is put with `Actor.SetLocation` (FarMoveActor), which fires the level's touches** |

The rows in bold are the sequel-only gaps; all are fixed under ME1's existing rule in `game/SequelWalk.inc`, with `mevr convo
walkguard off` as the old walk for the A/B (section 4).

## 3. Sampled plays on ME3 (fake headset), one scene per kind

Stretch `20261128-174452-857-LE3-aud3-le3` (`prep.ps1 -Holder AUD3 -Game LE3 -RendererPreview`, `launch.ps1`, `load.ps1 -Save
John_12_Vanguard_021024_46e6e39\Save_0090.pcsav`: the save opens the docking officer's wheel, `mevr convo pick <n>` rides to a
ward, `tools\game-watch.ps1 -UntilWorld` after each), each scene by `tools\le2-halcyon-run\conversation-walk.ps1 -Game LE3
-Start fire:<class>:<start> -Rule wheel|always -Stances`; the runner's `-Rule` went with the switch on 2026-11-28 (its session folder `conversation-walk-<tag>-<time>`). The test stick
(`mevr convo walk`) is pushed 3 s at each of the first two wheels while the wheel is up and 3 s during the line after the pick.

| Scene (kind; census classes) | Run | Held | Wheel up | Stick pushed / walked | Held by | Findings (scene_audit) |
|---|---|---|---|---|---|---|
| `citdoc_vengeance_sommers_d` (stage; pace 2.6 m, wheel, trigger) | A: rule wheel, triggers all (`sommers-wheel-174659`) | 63.8 s | 6.7 s (10%) | 6.0 s / 0.7 s, 1.01 m | the wheel 3.0 s, a trigger's edge 2.3 s (`BioTriggerStream_16`; 18 triggers and volumes within the circle) | face-off-you 41 deg (a bystander; FPC6 saw the same) |
| same, the rest held by hand | B: rule always, triggers all (`sommers-always-174852`) | 27.6 s | 10.2 s | 6.0 s / 3.3 s, 0.84 m (0.45 m with the wheel up, 0.7 m/s) | a trigger's edge 2.7 s (the same volume) | the same |
| `citwrd_aria2_oraka_d` (framed; seat in 8 lines) | A (`oraka-wheel-175328`) | 20.1 s | 0 | 0 / 0 | - (this plot's branch: 20 s, no wheel, never seated) | - |
| `cithub_avina_camps_d` (framed; the plain wheel conversation) | A: rule wheel, triggers all (`avina-wheel-175610`) | 24.2 s | 5.3 s (22%) | 9.0 s / 3.3 s, 1.23 m | the wheel 3.0 s, a trigger's edge 2.7 s (`BioTriggerStream_27`; 17 within the circle) | too-close 0.41 m (the test push walked into the hologram: section 4.3) |
| same, again | B: rule always, triggers the script's (`avina-always-175711`) | 19.0 s | 11.4 s | 9.0 s / 5.5 s, 5.84 m (1.64 m with the wheel up) | a ledge 3.5 s; 7 of 18 triggers are the script's | face-off-you 45 deg (Avina's face after the player walked round her) |
| Purgatory's drink (a moment: the level's drink, a scene action's matinee) | A: rule wheel (`drink-wheel2-180042`) | 13.8 s | - | 6.6 s / 3.2 s, the view 4.50 m | a ledge 3.4 s (the bar) | 0 findings; the view joined Shepard 3.4 m away under a dip at the end |
| same, again | B: rule always (`drink-always-180121`) | 14.7 s | - | 7.2 s / 0 | a scene action has his hands 7.2 s | 0 findings |
| ME3's prologue (`open BioP_ProEar`, the owner's opening): `proear_walk2trial_m`, `proear_trial_m` (acted on), `proear_elevator_v` (framed; the walk-and-talk with Anderson, lines walk him 33 m) | the module's own verdicts (`proear/open.txt`) | - | - | - | walk2trial and trial on the 3D screen by the acted-on table; **the walk-and-talk on the 3D screen by the load rule** (opened after the intro movie: no 3 s on foot) | - |
| `proear_elevator_v`, held by force (`mevr convo world on force`, rule always) | a test only: players never hold it | 21.9 s | 0 | 6.0 s / 0 | **no floor under it** 6.0 s (the lift's floor is an actor: fixed after, section 4) | 8: too-close 0.33 m, in-a-line, speaker-hidden, eyes-off-body 0.40 m, person-not-drawn: people walking past a player held still; the circle followed the scene's walk 2.21 m |
| `proear_anderson_debris_m` (framed; an on-foot walk-and-talk, a line walks him 4.8 m) | fired from its start (inputs 0 and 1) after `mevr setloc` | - | - | - | not started (its owner was left at the prologue's start) | - |

What the numbers say (each is one sampled run; the test stick stands in for the player's):

1. **The trigger guard is what stops a walk in ME3's hubs, not the wheel.** In both hub conversations the walk ran into a
   streaming volume's edge (`BioTriggerStream_16` at the Presidium, `_27` at the Refugee Camp) after about a metre: 17 to 21
   triggers and volumes stand within the circle there. Only 7 of the 18 at the Refugee Camp are triggers the level's script
   listens to (`worldMoveTriggers 2`); with those only, Avina's walk went on until a ledge (5.84 m walked).
2. **The wheel's share of a conversation is the player's reading time**: 10% and 22% of the held time where the runner picked at
   once (the A runs), 60% where it waited 4 s at each wheel (Avina's final play). A player who reads the replies is held by the wheel
   much of every wheel conversation under today's rule: this is the "previous rule where we don't allow Shepard to walk" the owner
   would meet most ([verify] the share in the headset).
3. **The scene's asks for Shepard jump per line on ME3** (Sommers: 2.6 m, then 7.4 m between lines; 531 track moves withheld):
   the lines place him for their shots rather than walk him, so `cw::FollowSceneWalk` followed 0.15 m of it (it follows only
   continuous moves, by design).
4. **A scene action holds the moment's walk under the owner's direction** (the drink: 7.2 s held) and today lets the player walk
   4.5 m away from the bar while his glass is in Shepard's hand (the view joined him under a dip at the end).
5. **The hub people are stunt actors**: nobody walks into a circle (ME3, section 9.3 of research/le2-conversations-in-world.md);
   the walk is the player's alone.

## 4. The fixes under existing rules, with their A/B

1. **ME1's walk guard on the sequels** (section 2's bold rows; `game/SequelWalk.inc`; A/B `mevr convo walkguard on|off`, off is
   the walk before this lane). On ME3 it refused steps at ledges (Avina's platform 3.5 s, the drink's bar 3.4 s) and, with ME1's
   trigger rule, at streaming volumes; walls refused nothing in the runs. ME1's keys are read (defaults unchanged).
2. **The trigger rule on the sequels is the script's** (`worldMoveTriggers 2`, the sequels' default; ME1 keeps 1). ME1's rule
   (every `Trigger`/`TriggerVolume`, `1`) is what research/69 item 5 built on ME1, where a second touch of a streaming volume ended
   the council's hearing. On ME3 it stopped both hub walks at a streaming volume after a metre (section 3, point 1), where the
   sequels had walked across everything until now; the census counts 551 of ME3's 4,209 placed triggers whose touch the level's
   script listens to (13%; streaming volumes 29 of 1,416). Mode 2 refuses a step across the edge of those only (an enabled
   `Engine.SeqEvent_Touch` with a touch left naming the trigger), so the walk never fires the level's script, and streaming
   volumes without a script let it through. `mevr convo walktriggers all|script|off|auto` A/Bs it (Avina: 7 of 18 guarded).
   **The owner may prefer ME1's 1** (section 5.6, Q2).
3. **People kept clear of the drawn eyes** (with the guard): ME3's eyes are drawn about 0.3 m ahead of his pawn, so the walk's
   0.7 m from the pin left the eyes 0.41 m from Avina's hologram (`too-close` in the A run). The clearance is now taken from the
   drawn eyes (the pin's own when the view walks apart).
4. **A stick still out through a cut walks only once let go** (ME1's 2026-11-13 rule; part of the one rule; counted from each scene's
   start, so a Stay opening latches nothing). Not reached in a run (no cut with the stick held).
5. **The seat holds the moment's walk** (ME1's "the stick walks everywhere but a seat"). Not reached in a run (Oraka's branch
   never seated him; the drink's seat is a place only in its booth walk).

ME1 is unchanged by compiled code: the LE1 mod's 252 objects built with main's `core/vr/ConversationWorld` and with this
branch's, compared by their non-debug sections (`scratch/aud3/objcmp.py`, private): 250 identical, `Mod.obj` by its
`__DATE__`/`__TIME__` strings only, `core/vr/ConversationWorld.cpp.obj` by the new functions alone (`DecideWalk`,
`FollowSceneWalk`, the switch's parser and two `Name`s) and their unwind tables. `game/ConversationWorld` (ME1's module) identical. So
ME1's regression set was not run.

## 5. The walking question

### 5.1 Where the player can't walk today on ME3, and why

Today = main before this lane, first person on (`[Cinematics] conversations = world`). By the census (section 1) and the runs
(section 3):

| Why he can't walk | Where (ME3) | How long |
|---|---|---|
| **the scene is on the 3D screen** (no first person at all) | 308 of 843 conversations by the generated tables (170 no place for the player, 138 someone acts on Shepard), and at run time every conversation the game opens around a load or a movie (the docking officer's call; the prologue's walk-and-talk with Anderson, section 3), the presence rules at the opening, a moment's remote shots | the whole scene |
| **the wheel is up** (the stick is the wheel's) | 522 of the 535 held in the world have a wheel | 10-22% of the held time where the runner picked within a second (Sommers A, Avina A), 60% where it waited 4 s at each wheel (Avina final2: 11.5 of 19.1 s): the share is the player's reading time, so for a player who reads the replies the wheel holds him a large part of every wheel conversation |
| **the stick that picked is still out** (the latch) | every pick | until let go (fractions of a second) |
| **seated** | 38 conversations seat Shepard in some lines; 39 level matinees seat him | the seated lines |
| **the circle** (4 m round where the conversation began) | 101 conversations whose lines walk Shepard past 4 m | from the circle's edge on; on ME3 those asks are mostly a line's placement for its shot, not a walk (Sommers, section 3) |
| nothing else on the sequels before this lane | - | - |

Before this lane the sequels' walk stopped at nothing else: it went through walls, off ledges and across every trigger
(firing the level's touches), which ME1 never allowed (section 2). With ME1's guard (section 4) a player now also meets ledges,
walls and (with ME1's trigger rule) streaming volumes; with the sequels' script-only rule, the level's script triggers only.

### 5.2 Which of these the owner met as "not allowed to walk"

The owner's own words fit two of them: "that previous rule where we don't allow Shepard to walk" is the standing rule of
2026-11-10/11 (the player "frozen only while the wheel is up", ME1's `cw::StickWalks`, carried to the sequels on 2026-11-19); "in
some instances we can't walk at all" fits the scenes on the 3D screen (308 of ME3's 843 by table, and every scene opened around a
load, ME3's prologue walk-and-talk among them), where there is no first person to walk in. Not the trigger guard or walls (the
sequels had none in his builds), not the leash's edge in an ordinary hub conversation (4 m is more than ME3's hub talks use: Sommers
and Avina stayed within 2 m without the stick). [verify with the owner: which scene he was in.]

### 5.3 "Imperative", derived from the data

Counted over the 535 conversations held in the world (a conversation can have several):

| class | conversations | why it must hold the stick | held how long |
|---|---|---|---|
| seat | 38 | the owner's exception: "if he's seated then he can't move" | while seated |
| black (a black-screen track, a start out of black) | 122 | the game's black covers a cut that moves the player with Shepard (`worldBlackMoves`): a step in the black is a step in the wrong place | the black and 1.5 s after |
| ride (a shuttle, a car, a lift, a door the scene runs) | 41 | what he stands on moves: a step off it is a step into the air or a wall | while it moves |
| scene action (a line or matinee where the player performs a hand action) | 3 (+ the level matinees of the table) | the action is at a place (the glass on the bar) | while the action has his hands |
| a step across the edge of a trigger the script listens to | per step (17-21 triggers and volumes within the circle in ME3's hubs; 7 of 18 the script's) | the touch fires the level's script mid-scene | that step |
| a ledge, a wall | per step | the floor and the walls | that step |

Not imperative by the data: the wheel (522: the owner wants walking there), the scene walking Shepard (167: his walk is
withheld at the source already, the player is never moved; the circle can follow), framing (565), someone else seated (111). 174
of the 535 have at least one imperative class somewhere; 361 never do.

### 5.4 The rule behind the switch, and its A/B per kind

History: as built by this lane on 2026-11-28 and A/B'd below; the owner's answers the same day (5.6) kept items 2 to 4 and removed
item 1 with its switch (lane WALK1). The switch (2026-11-28, removed): `[Cinematics] worldWalkWheelUp = 1` (`mevr convo walkrule
always`, 2026-11-28, removed; default 0) was the owner's direction as a rule (the core's "always" rule, unit-tested then):

1. the left stick walks in every held scene, the wheel up included, at a capped speed (0.7 m/s, half the walk's 1.4)
   while the wheel is up;
2. inside the circle `worldMoveLeashM` (4 m) round where the scene began, which follows the scene's own walk of Shepard while it
   moves continuously (`cw::FollowSceneWalk`, a jump past 1.5 m between two asks left where it was);
3. held only by the imperative classes of 5.3 (`cw::WalkHold`: seat, black, ride, action; per step: ledge, wall, the script's
   trigger, a person);
4. a stick still out through a cut walks only once let go (as today).

The A/B per kind (section 3's table): the plain wheel conversation (Avina) walked 1.64 m with the wheel up under B and none under
A (held 3.0 s by the wheel); the stage with a line walk (Sommers) 0.45 m with the wheel up under B before the trigger edge, none
under A; the moment with a scene action (the drink) held 7.2 s under B, walked 4.5 m away from the bar under A. Not reached: a
seat in a conversation (Oraka's branch), a ride, a black-screen line, a real walk-and-talk in first person (ME3's prologue
walk-and-talk opens around a movie and stays on the 3D screen by the load rule for every player: section 3). On ME2 (section 8),
Samara's starter: 2.69 m walked under A (the wheel held 10.0 s of 15 s pushed), 5.77 m under B (2.85 m with the wheel up).

### 5.5 What the player would see and feel, kind by kind

As offered on 2026-11-28 (A today's, B the switch). Under the owner's answers (5.6) the first bullet is A's (the wheel up keeps the
stick) and every other bullet is B's: the circle following a walk-and-talk, the seat, a ride, the black and a scene action holding.

- **A wheel conversation (most of ME3's 535):** under B the stick walks while the replies are up, at half speed; **the same
  stick steers the game's wheel** (the controllers reach the game as pad 0's left stick, `game/GamepadBridge`), so the reply
  under the stick's direction is highlighted while he walks, and A picks it. A flick to choose walks a few centimetres; a walk
  across the room highlights the replies on the walk's side. ME1's latch has nothing left to do with the wheel (the reply's stick
  was walking already); it still holds a stick pushed through a cut. Under A nothing changes from today.
- **A stage conversation with lines that place Shepard (Sommers):** the circle stays where the scene began (the lines' places jump);
  the player walks within 4 m; the speaker's head follows the eyes as far as the look-at chain reaches (bodies of hub stunt actors
  never re-face: Avina's face was 45 degrees off the eyes after he walked round her).
- **A walk-and-talk in first person:** the circle walks along with the scene's walk of Shepard (his own walk is withheld, so the
  player is never carried): he can follow at his own pace and fall behind; the people walk on (their authored tracks). Not seen
  in a run.
- **Seated:** held still in both rules; head tracking stays.
- **A ride, the game's black:** held while the floor moves or the screen is black; the stick walks again after.
- **A moment with a scene action:** held while the action has his hands (B); today he can walk off and the view joins Shepard
  under a dip at the end (A).
- **A hub:** streaming volumes no longer stop the walk (the script's triggers only, both rules); ledges and walls do.

### 5.6 Options for the owner, with the recommendation

**The owner's answers, 2026-11-28** (binding on the sequels; ME1 is not part of them):
- **Q1 (a).** "When wheel is up we'll maintain not being able to walk." The wheel-up walk (option (b), built behind a switch) is
  rejected; it is removed, not kept behind a setting (the owner's standing practice).
- Then "Yes" to the rest of the rule for the sequels: with the wheel down the left stick walks at up to 1.4 m/s
  (`worldMoveSpeedMS`) inside 4 m (`worldMoveLeashM`); no walk while the wheel is up, after a pick until the stick is let go (the
  latch, also through a cut), while seated, during the game's black screens (and 1.5 s after), on a moving lift or ride, or during a
  scene action that has his hands; a step stops at walls (the door-aware actor trace), ledges, people and the triggers the level's
  script listens to. So **Q2 (b) on the sequels** (`worldMoveTriggers 2`, now the owner's choice; ME1 keeps 1), **Q3 (b)** (the
  circle follows a walk-and-talk: `cw::FollowSceneWalk`'s following, continuous moves only, a jump over 1.5 m leaves the centre),
  **Q4 moot** (no walk with the wheel up, so no speed for it), **Q5 not answered** (the scenes opened around a load stay on the 3D
  screen).

**What lane WALK1 changed (2026-11-28):** one rule, no switch. `cw::DecideWalk(latch, facts)` is `cw::StickWalks` (the wheel up;
the latch, the cut's included), then the seat, the black, the ride and the action, in that order; `WalkDecision` lost its speed
scale. `cw::FollowSceneWalk(state, start, sceneWants, jumpUnits)` always follows; the sequels' walk calls it every tick of a held
conversation, the walk held or not (a scene walking him while the wheel is up is still one continuous walk), and a move of the
circle's start after the opening (the black's move, a scene place's walk-in or move under a dip) starts it again round the new
place (under the switch the followed centre had stayed at the old start). Removed: the "always" rule, its parser and name, the
`[Cinematics]` switch and its speed key, the console word, the runner's `-Rule` (a set entry asks for the walk's runner with
`walkCheck`), the records' `player.walk.rule` (no tool read it). Kept as a check: `wheelUpWalkedM` (the `walk:` end line's
"m of it with the wheel up"), which should read 0. Unit tests: `tests/ConversationWorldTests.cpp` `TestSequelWalk`. The run is in
section 9.

**Q1. Walking with the wheel up.**
- (a) Today's rule: the wheel up keeps the stick (the default; **the owner's answer**).
- (b) **The owner's direction as built:** the stick walks with the wheel up at half speed (0.7 m/s) and steers the game's wheel at
  the same time; held only where imperative (5.3). One switch (2026-11-28, removed the same day).
- (c) As (b), but the wheel steered by the right stick while it is up (the left stick only walks; no turning while the wheel is
  up): a host change in `plugin/PadMerge` (the ME3 slice had it before 2026-11-19, the owner chose ME1's sticks then). Not built.
- (d) As (b), but the wheel picked by pointing the hand at it and the trigger (the left stick only walks). Not built.
- **Recommendation: (b) on the sequels for the owner's headset try**, then (c) if picking a reply while walking turns out
  awkward. (b) is built, behind one switch, and needs nothing new on the host.

**Q2. Which triggers stop the walk** (all three games' key `worldMoveTriggers`).
- (a) ME1's: every trigger and volume (`1`): on ME3 the walk stops at a streaming volume about a metre into hub scenes.
- (b) **The script's triggers only** (`2`, the sequels' default in this lane): the walk never fires the level's script; streaming
  volumes without a script let it through.
- (c) None (`0`, the sequels before this lane: a walk could fire the level's touches mid-scene).
- **Recommendation: (b) on the sequels**, and on ME1 too after its regression set (ME1's council case is a volume the script
  listens to, still guarded).

**Q3. The circle in a walk-and-talk.** (a) Round where the scene began (today); (b) **following the scene's own walk of Shepard**
(built under (b) of Q1). **Recommendation: (b)**; it changes nothing where the scene only places him per line (Sommers).

**Q4. The speed cap with the wheel up.** 0.7 m/s (half of `worldMoveSpeedMS` 1.4) as built (its key removed with the switch); or
the walk's own 1.4. **Recommendation: 0.7** until the headset says otherwise.

**Q5. Scenes the game opens around a load or a movie** (ME3's prologue walk-and-talk, the docking officer's call): on the 3D screen
for every player today (holding one stopped the load after it, research/le2-conversations-in-world.md 11.2). (a) As today; (b)
held in the world once the load's cause is known (the mechanism is still [verify]). **Recommendation: (a)** until the cause is
read; this is the largest "can't walk at all" class the owner can meet on ME3 after the tables.

### 5.7 ME1

The same rule could be ME1's (the owner's answers of 2026-11-28 are the sequels' only): `cw::DecideWalk` is ME1's `cw::StickWalks`
and seat plus the black, a ride and a scene action, so ME1's `MovePlayer` calling it would hold the walk in those too (a change of
ME1's behaviour, to be shown by its regression set), and then take the trigger mode (`worldMoveTriggers 2`). That is an ME1 batch
with its regression set (`tools/conversation-audit.ps1` and its canaries); until then ME1 keeps its own rule.

### 3.1 The final plays and ME3's baseline

After the fixes (the script's triggers, the eyes' clearance, the seat waiting while the stick walks, moments named by their
matinee), with today's rule: Avina (`avina-final2-181712`): 0 findings, 19.1 s held (the wheel up 11.5 s), the stick walked 4.00 m,
held only by the wheel 6.0 s; the drink (`drink-final-181926`): 0 findings, the view walked 5.14 m, a ledge 3.9 s. Before the seat
fix one replay (`avina-final-181430`) logged "Shepard sits down (his head -0.24 m above his place)" one step into a walk (the seat
rule reading his place ahead of his posed head) and held the stick 0.1 s.

**The regression set and its baseline:** `tools/conversation-audit-set-le3.json` (the scenes, their routes and what each must show),
`tools/conversation-audit-baseline-le3.json` (written by `python -I tools/conversation-stance.py --baseline-write
tools/conversation-audit-baseline-le3.json <the records>` from Sommers' A run and the two final plays: `LE3:citdoc_vengeance_sommers_d_dlg`
with its known `face-off-you`, `LE3:cithub_avina_camps_d_dlg` clean, the drink's moment by its matinee clean). To judge a later change:
play the set's scenes (until lane AUD2's sequel runner plays the file by itself, `tools\le2-halcyon-run\conversation-walk.ps1` or
`conversation-world.ps1 -Stances` per entry), then `python -I tools/conversation-stance.py --baseline-compare
tools/conversation-audit-baseline-le3.json --since <the plays' start>` (exit 1 on a regression).

## 6. What to do next, in order (each step names its check)

1. **The owner's answers to 5.6**: given on 2026-11-28 (Q1 (a), Q2 (b) on the sequels, Q3 (b), Q4 moot, Q5 not answered).
2. **Done (lane WALK1, 2026-11-28):** the answers as the sequels' one rule (5.6, "What lane WALK1 changed"; section 9 its run).
   Check: Sommers or Avina with `tools\le2-halcyon-run\conversation-walk.ps1 -Game LE3`: `walked ... m of it with the wheel up`
   reads 0 and the wheel holds the stick, and the set's baseline holds (`tools/sequel-conversation-audit.ps1 -Game LE3`).
3. **ME1 on the same rule** (5.7), an ME1 batch: in `game/ConversationWorld.cpp` `MovePlayer`, replace `cw::StickWalks(gC.wheelStick,
   gC.wheel, pushed)` and the seat checks by `cw::DecideWalk` with ME1's black, ride and scene-action facts (a change of behaviour
   where those hold: show it with ME1's regression set, `tools\conversation-audit.ps1 -IgnoreSlot` and `-Canaries`), then read
   `worldMoveTriggers 2` there too; the owner's yes first.
4. **A walk-and-talk in first person on ME3** (not reached): a save on foot before `proear_anderson_debris_m` (the prologue's
   `BioD_ProEar_210Child`, its owner Anderson beside Shepard), Grissom Academy's `cerjcb_facility_walkntalk_m` or the Normandy's
   `nor_anderson_give_apt_d`; check the circle follows (`player.walk.followedM` in the records) and the walk-along of the people.
5. **Seats and rides in a held conversation** (not reached): Joker's `citprs_joker_talk1_d` (seated in all 26 lines; Presidium
   P2, another plot), a shuttle ride (`cat002_shuttle_ride_m`, Shepard seated, a ride group): the seat and ride holds (the rule's
   since 2026-11-28), and the lift's floor fallback (section 4).
6. **The scenes opened around a load** (Q5): read why holding one stops the load after it (research/le2-conversations-in-world.md
   11.2, [verify]) before holding ME3's prologue walk-and-talk in the world.
7. **ME2** (lane AUD2's game): the rule on more ME2 scenes than section 8's one.

## 7. Not verified, and what only the headset can judge

- Not reached by script on ME3: a seat in a held conversation, a ride, a black-screen line held, a walk-and-talk held normally
  (the prologue's opens around a movie; the on-foot one didn't start from its action), the circle following a real walk.
- The test stick never steers the game's wheel (it is the mod's alone): the conflict of 5.5 (walking with the wheel up highlights
  replies) is by construction, not measured.
- The headset (notes/headset-checklist.md, "Walking in the sequels' first-person scenes"): how the stops at ledges and walls feel,
  the holds in a black screen and on a moving lift, the drink's hold, walking along a walk-and-talk, the hologram's face after
  walking round her.

## 8. One ME2 scene, the switch's A/B (stretch `20261128-184641-792-LE2-aud3-le2`; the switch removed on 2026-11-28, section 5.6)

`prep.ps1 -Holder AUD3`, `launch.ps1`, `load.ps1 -Save John_12_Soldier_190924_4ee650d\Save_0036.pcsav` (the Normandy), Samara's starter
(`conversation-walk.ps1 -Game LE2 -Start fire:SFXGame.SFXSeqAct_StartConversation:Dialog_Samara.SFXSeqAct_StartConversation_0 -Pitch
-25`), each run on a fresh conversation (her wheels answered by `mevr convo pick` until it ended); restored with 0 differences.

| Run | Held | Wheel up | Stick pushed / walked | Held by | Findings |
|---|---|---|---|---|---|
| first try, rule wheel (`samara-wheel-184755`) | 30.1 s | 15.3 s | 13.3 s / 0 | the wheel 8.7 s, **no floor under it 4.6 s: every step** | clean |
| A: rule wheel (`samara-wheel3-185216`), after the fix below | 48.8 s | 24.2 s (50%) | 15.0 s / 1.9 s, 2.69 m | the wheel 10.0 s, no floor under the step 3.1 s | 0 |
| B: rule always (`samara-always-185104`) | 48.8 s | 24.0 s | 15.0 s / 6.2 s, 5.77 m (2.85 m with the wheel up) | a trigger the script listens to 6.0 s (`BioTriggerVolume_26`; 14 of 27 within the circle on the Normandy's deck are the script's), no floor under the step 2.9 s | 0 |
| the broken run, guard off (`samara-noguard-185331`) | 49.7 s | 25.0 s | 15.0 s / 5.0 s, 6.93 m | the wheel 9.9 s only: across the triggers and edges the guard stops | 0 (the audit has no rule for a walk through a wall or a trigger: section 7) |

**Fixed in the run:** on the Normandy's observation deck ME1's floor rule refused every step ("no floor under it", here and there):
the trace finds no floor under Shepard's own place there. When nothing is found under where he stands the step keeps its height and
only the walls judge it (logged once: `the walk's floor trace finds no floor under Shepard's place here`); a floor here and none
under the step is still an edge.

## 9. The rule made the only one: the sampled run (lane WALK1, 2026-11-28)

What changed is 5.6's "What lane WALK1 changed"; the rule is unit-tested (`TestSequelWalk`); build-trilogy and build-mono 93/93.
**ME1 unchanged by its compiled code:** the LE1 mod's and host's 413 objects built in `build-trilogy` from main's four changed
sources (`core/vr/ConversationWorld.hpp/.cpp`, `game/SequelConversationWorld.cpp`, `game/SequelWalk.inc`) and from this branch's,
compared by their non-debug sections (sections keyed by their COMDAT symbol, associative `.pdata`/`.xdata` by the function they
unwind, relocations by symbol name; `.chks64` left out): 408 identical; `core/vr/ConversationWorld.cpp.obj` (mod and host) only in
`DecideWalk`, `FollowSceneWalk`, the removed rule's parser and name, `WalkDecision`'s constructor (its speed scale gone) and their
unwind data and strings; `Mod.obj` by its `__DATE__`/`__TIME__` strings, the host's `Entry.obj` and `MainMenuSettings.obj` by the
build's version stamp (the commit it was built at). `game/ConversationWorld` (ME1's module) and the LE1 build of the sequels'
module identical; nothing of ME1's calls `DecideWalk` or `FollowSceneWalk` (grep). So ME1's regression set was not run.

**ME3** (stretch `20261128-195659-547-LE3-walk1-le3`, `tools/sequel-conversation-audit.ps1 -Game LE3 -NoPrep -Only ...` and
`conversation-walk.ps1` in place; restored with 0 differences), the defaults (the rule, `worldMoveTriggers 2`, `worldStartPlace =
scene`):

| Scene | Opening | Stick pushed / walked | With the wheel up | Held by | Against the baseline |
|---|---|---|---|---|---|
| Avina (the set's route: the ride leaves the player 25 m off) | cut | 9.1 s / 6.0 s, 5.39 m | 0.00 m | the wheel 3.0 s | `face-off-you` 41 deg (a stunt actor after the walk), median 25 -> 33 deg: the opening is a cut here, the baseline's play was a stay |
| Avina again, in place (as the baseline's play was made) | walk in (the mark 3.49 m away: the circle round it and the ring there, `worldStartPlace = scene`) | 9.0 s / 0.5 s, 0.55 m | 0.00 m | the wheel 6.0 s (the first push too: the wheel came up at once); the last push's other 2.5 s at the circle's edge (counted nowhere then: fixed below) | 0 findings, 0 regressions |
| Purgatory's drink (the moment, fired twice as the set notes) | moment | 9.9 s / 0, 0.00 m | - | **a scene action has his hands 9.9 s** (all of it); the view joined Shepard 0.00 m away at the end | 0 findings, 0 regressions |
| Sommers (the set's route) | cut (95.85 m off) | 9.0 s / 4.5 s, 3.21 m | 0.00 m | the wheel 3.0 s, a trigger the script listens to 1.5 s (`BioTriggerVolume_11`) | 0 findings; "no look meant for the player": the game's own look target of the speaker never named Shepard in this play's lines (16 records of the baseline's did; the other speaker hidden in both) |

So the wheel up holds the stick in every scene (0.00 m with the wheel up throughout), the wheel down walks at 1.4 m/s, and the
drink that walked the view 4.5-5.14 m from the bar under the old default (sections 3 and 3.1) is held for the whole drink. Neither
baseline was changed: the drink's entry holds no walk figure, and Avina's and Sommers' differences are the route's opening and the
lines played, not the rule. **Found and fixed in the run:** a push refused on the circle's edge was counted nowhere (StepPlayer's
slide can leave him a hair outside it; a step outward is then refused without `atLeash`): the sequels' stats count it as the
circle's edge since (measurement only). **Not reached:** a black screen, a ride or a seat in a held conversation, a walk-and-talk
that walks Shepard continuously (Sommers' asks jump: `followedM` 0.00).

**ME2** (stretch `20261128-202145-959-LE2-sequel-audit`, `tools/sequel-conversation-audit.ps1 -Game LE2 -Only
LE2:procer_vixen_intro_d,LE2:normw_starter_h`, prep to restore, 0 differences): Miranda's first meeting pressed from 3 m back (the
set's entry since this lane, research/96 3.3's case) opened as a walk-in with the circle round Shepard's mark and the ring there by
the default (`the scene's place (worldStartPlace = scene): a walk-in to Shepard's mark 1.83 m away`), the stick walked 1.12 m toward
it in 4 s, 0.00 m with the wheel up (5.0 s of 59.6 s held); findings the baseline's union (the circle's doorway finding of research/96
2.2); Samara's starter clean. 0 regressions; the baseline's Miranda entry now names its opening `walk in` (the 3 m start), nothing
else changed.

**Avina's entry and its baseline made to agree (lane CIRC1, 2026-11-28).** The set's route for `cithub_avina_camps_d` (`mevr convo
pick 1`, the ride from the docking officer's wheel) leaves Shepard about 25 m from Avina, so the scene opened as a Cut, while the
baseline's play (`avina-final2-181712`, section 3.1) was made in place after the earlier plays of that stretch: a stay, Shepard's
pawn at (-13889, 7609, -171510) facing -90, the stage's mark 0.80 m away. The table's `face-off-you` against a clean baseline and the faces'
median 25 -> 33 deg were that mismatch, not a regression. **Both were done, in this order.** First the route: the entry is the
set's plain wheel conversation (the kind no other entry covers), and a Cut from 25 m tests the Cut's placement, which Sommers' and
the refugee leader's entries already do. The route now ends `mevr instances SFXGame.SFXPawn_Player TheWorld`, `mevr setloc 0 -13889
7609 -171510` (the drink entry's idiom: Shepard's pawn where AUD3's play began), and the entry's `faceYaw -90` faces him as it did
(`conversation-walk.ps1 -FaceYaw`, new: `Steer-Face`, the console's `set <controller> Rotation`, as `conversation-world.ps1`'s;
`tools/sequel-conversation-audit.ps1` passes an entry's `faceYaw` to it now). Three plays (stretches `20261128-221052-659`,
`-222200-358`, `-222742-840`, each `-LE3-sequel-audit`, restored with 0 differences): every one opened as the baseline's did, **a stay,
the stage's mark 80 units away (-99 up)**; facing as the ride left him (169 deg) the walk check's first push walked him 6.64 m past
her (`speaker-behind`); facing her (-143 deg) his eyes stood 0.36 m from her at once (`too-close`, `look-at-body`); facing -90 as
AUD3's play, the eyes at (0, -35, 87) from his pawn exactly as then, the first push still walked him 4.47 m away from her
(`speaker-behind` 147 deg, `face-off-you` 43 deg, median 42). That push is the difference left: AUD3's play was a second firing in an
open session, where her wheel came up at once and every push was held (`the stick is pushed and doesn't walk: the wheel is up`);
played fresh from the save her first line comes before the wheel, so the first push walks. The set always plays it fresh, so
**the baseline's Avina entry was then re-recorded from the route's play** (`face-off-you`, `speaker-behind`, median 42 deg, 15
records; one play): the entry and its baseline now agree (0 regressions judged again against it). Not a circle matter: Avina is a
stunt actor and nobody walks (`1 joined, 0 walked`). Sommers in the first stretch: clean, 35 records, a Cut 95.85 m off as before; the
compare's "no look meant for the player any more" is research/97 section 9's (the lines played), not this lane's.

**The sequels' live audit seen in a run** (lane SCN1's `AuditStep`, merged from main before these plays): every held conversation
ended with its `conversation world: summary {...}` line (Sommers, Avina, each play), the audit lines named what the records found
(`audit: speaker-behind ... 161 deg`, `audit: too-close ... 0.37 m`), no fault or stand-down of the audit in the logs, and `python -I
tools/conversation-session.py --game LE3 --log <the stretch's logs\LE3MEVR.log>` read the run (both conversations, their openings,
`audit:speaker-behind ... 14.4 s`; exit 0).
