<!-- SPDX-License-Identifier: MIT -->
# 75. Scene actions: the player performs Shepard's scripted hand action

The owner, 2026-11-20 night, of ME3's Purgatory drink: "We see it physically in front of us. We pick it up ourselves through the
model. There's no animation. We pull the drink up to our lips, all in VR. And then [if the drink is the one that knocks Shepard out]
the screen fades to black and we pass out." Then: "Yes please. This will be a part of a core rule set. For things like actions, we
should try and build an interaction system to allow this to scale."

Lane ACT1 built the system (a shared core, a generated table, one game module with a per-game adapter), Purgatory's drink its first
scene and ME2's Kasumi bar its second. Lane ACT2 (2026-11-20 night) made **the rule** (section 0) the system's and put the glass on
the bar within reach (sections 3 and 10). It runs only where first person in scenes is on (`[Cinematics] conversations = world`, the
experimental option, off by default). This note is the design and the guide to adding a kind or a game; what was seen in the game is
section 7.

## 0. The rule: Shepard's authored animation never plays in first person

The owner, 2026-11-20 night: "The scene at once, it will be strange to ever have Shepard's animation ever take place. This is a
rule." And then: "my rule about playing Shepard animations while in first person is a general rule." So, for the whole mod, not
only scene actions: **in first person, Shepard's authored animation never plays on the body the player sees.**

In the scene-action system (built, ACT2):

- The core has no phase in which the matinee runs at its own rate (`vr::scene_action::ShowsAuthored` is false for every phase; the
  test `NoAuthoredPhase` walks them). The arms are the controllers' in every phase but Idle (`OwnsArms`).
- Every way out of an action is **the end at once** (phase `Ending`): put down after the drink, B, the offer's timeout (`offerS`),
  the console's cancel. The module plays the held matinee through to its end at `PlayRate` 1000 (`mevr action endrate <x>`), so
  its rest passes in one tick (measured: 1 tick, 0-16 ms, on ME3 and ME2; 2 ticks once), its own end firing its `Completed`
  output exactly as a normal end does (the drink count, the cinematic mode's end, the knock-out's black screen and booth walk).
  The rate is put back once the matinee is gone.
- The drink no longer plays the matinee to its effect key: the world glass stays in the player's hand until it is put down.
- After the end the glass stays where the player put it (section 3), nothing jumps.

**What still conflicts with the rule (to be replaced by the coordinator's audit lane, not by this one):** wherever scene actions
don't act, the sequels' moments still show the authored animation on Shepard's body under the head drive and the scene's hands
(lanes FPC7 and FPC8: `[SceneActions] on = 0`, a scene not in the table, a row not enabled, a matinee found past its hand key); the
knock-out drink's booth walk and seat (section 6) are the moment module's authored animation; seats, conversation gestures and
ME2's Kasumi bar, whose matinee's first frame already leans Shepard over the bar (section 10.3), likewise. None of these are
fallbacks of the rule: they are the places it does not reach yet.

## 1. The pieces

| Piece | File | What it does |
|---|---|---|
| The table | `src/core/vr/SceneActionTable.inc` (generated), `tools/scene-actions.py` | one row per scene: game, level package, the matinee's path, kind, enabled, confidence, the world prop's group, the hand props, the keys |
| The core | `src/core/vr/SceneAction.{hpp,cpp}` (MIT, pure) | the lookup (`Find`), the phases (`Begin`, `Advance`, `Force*`), the gesture (`AtMouth`), which phases own the arms, hold the matinee or end it at once, where the prop is offered and put down (`OfferPlace`, `PutDownPlace`) |
| The module | `src/game/SceneAction.{hpp,cpp}` | finds the playing matinee, holds it, puts the prop on its surface within reach, carries it, ends the matinee at once, puts the rate back |
| The adapters | `src/game/SceneActionSequel.inc` (ME2, ME3), `src/game/SceneActionLe1.inc` (ME1: no held scene yet) | what a held scene is in that game: on, held, serial, the view with him, the held frame, the dip counter |
| The scene module's seams | `src/game/SequelConversationWorld.*` | `Moment()` (the facts), the moment held at once for a claimed matinee, the head drive's arms (`!scene_action::OwnsArms()`) |
| Tests | `tests/SceneActionTests.cpp` (in `mevr-tests`), `tests/SceneActionTableTests.py` (ctest `mevr-scene-action-table`) | the phases; the table regenerates unchanged from synthetic scenes (`tests/data/scene-actions-synthetic.inc`) |

## 2. The table

`python tools/scene-actions.py table scratch/hands-census/le2.jsonl scratch/hands-census/le3.jsonl --write` (the scans are the
census's raw records, research/74 section 1; they are game data and stay in `scratch/`). It classifies each scene with
`tools/hands-census.py`'s own rule and keeps the kinds asked for (`--kinds drink`, the default) rated **high**. Per row:

- `handStart`: Shepard's first key of that kind's word (the drink gesture `DP_LeanBar_Drink`): the matinee is held before it.
- `equip`: his first prop key that equips, at or after `handStart - 0.5`.
- `putDown`: the latest key after `equip` that unequips a prop that isn't a liquid (the latest across the matinee's shots:
  Purgatory's five shots put the glass down at 7.13, 7.97 or 8.55 s).
- `effect`: the first unequip of a liquid prop (`liquid`, `_drink`) before `putDown`; else the first `Empty` action; else the first
  `Drink` action; else the middle of `equip` and `putDown`.
- `propGroup`: a group that isn't Shepard's, has a drink word in its name or bound tag and a track that shows or hides it, the one
  named for what his hand takes first (ME2's `Glass`, not `Bottle_Red` or `LiquidVFX`).
- `enabled`: a level matinee (not a conversation line: a line's pause is unproven, research/74 section 9) whose keys make sense
  (`handStart < equip <= effect <= putDown <= end`).

Today: 50 rows (ME2 10, ME3 40), 2 enabled: ME3 `BioD_CitHub_WardsFlux` `Main_Sequence.Drinking.SeqAct_Interp_0` (hand 3.89,
equip 4.37, effect 6.22, put down 8.55, end 10.8; group `Glass` finding `Drinking_Glass`) and ME2 `BioD_Nor_280Kasumi`
`Main_Sequence.Drinks.SeqAct_Interp_3` (hand 1.16, equip 2.40, effect 3.12 = the `Empty` action, put down 5.14, end 6.59; group
`Glass`, tag `kasumi_glass`, which its own move track slides 17 units to Shepard over 0-1.7 s). The other 48 are conversation lines.
`mevr action table [all]` prints them in the game.

## 3. The phases (core `vr::scene_action`)

| Phase | Entered by | The module | Left by |
|---|---|---|---|
| Offer | `Begin` (the claim) | the matinee runs until its own camera has the view or 1 s (never past `handStart - 0.3`), then is held (`SeqAct_Interp.bPaused`; section 7 point 2); the prop put on its own surface within reach (below), the arms the controllers' | a grip squeezed (an edge, hysteresis 0.6/0.35) within `grabM` of the prop with the view with him: **Held**; B or `offerS` without a grab: **Ending** (no drink) |
| Held | Grabbed (a click; a tick on entering range before) | the world prop carried on the hand that took it (its transform in the hand's frame at the grab, the drawn wrist else the controller), `SetLocation`/`SetRotation` each tick | let go away from the mouth or the view leaving him: **Offer** (PutBack: the prop where it was offered); the prop within `mouthM` of the mouth (the drawn eyes' midpoint 8 cm down the head's up), its up axis tipped at least `tiltDeg` toward the face (`-forward`), for `holdS`: **Done** (Drunk); B: **Ending** (no drink) |
| Done | Drunk (a pulse) | the world prop stays in the hand (the matinee still held) | let go, B, or `drunkS` held: **Ending** (PutDown, the drink taken) |
| Ending | PutDown or Cancelled | the prop put down (on its surface where the hand let go, else where it was offered), the matinee played through to its end at once (`PlayRate` 1000): its `Completed` fires, the rest is the game's own (the drink count, the cinematic mode's end, the knock-out drink's black screen and booth) | the matinee gone: **Idle** (Ended: the rate put back, the prop left where it is) |
| (Ended) | the scene gone under the action (a load, a screen, the world mode or the setting off, a dip that ends the moment) | whatever is still there put back: the prop home unless the player put it down, the matinee's rate | |

**Where the prop is offered** (`OfferPlace`, the owner's "placed within reach in the bar"): the surface under the prop where it
stands is traced (`SurfaceUnder`: from 25 cm above it to 30 cm below, actors too, a pawn's hit no surface); the prop goes on that
surface at `reachM` (0.50 m) flat from the chest (the eyes' column), `sideM` (0.10 m) toward the player's right (the hand that takes
it), upright (pitch and roll 0, its own yaw), its own height over the surface kept. Where that point isn't over the surface (within
6 cm of its height), the nearest point on it along the way to where the prop stands, 4 cm in from the edge. No surface found: it
stays where it stands. **The put-down** (`PutDownPlace`): on the same surface under the hand when the hand is no more than 0.35 m
above it, else where it was offered; it stays there after the scene.

Under a dip from black (0.4 s after the scene's cut counter changes) nothing is judged or timed. The arms are the controllers' in
every phase but Idle (`OwnsArms`); the matinee is held in Offer, Held and Done (`HoldsMatinee`) and played through at once in Ending
(`EndsAtOnce`). While an action is in any of them the scene module holds the cinematic in first person at once (`Claimed()`): held,
the matinee never moves Shepard, so the moment's usual trigger (a move track walking him) would never come.

Settings (`[SceneActions]` in the settings file; starting values, the owner's to tune): `on` 1, `grabM` 0.10, `mouthM` 0.12,
`tiltDeg` 15, `holdS` 0.4, `offerS` 20 (0 never; the owner: "20 s is long enough"), `drunkS` 15 (0 never), `reachM` 0.50 (0 never
moved), `sideM` 0.10 (`bringM` is gone). Logs `scene action:`. Snapshot block `"mod"."sceneAction"`, records' `player.sceneAction`
(phase, the hand, each hand's distance to the prop, the prop's to the mouth, the tilt, the matinee's place, `drunk`, `ending`,
`propHidden`). Console `mevr action [status | on | off | auto | table [all] | where | surface | offer <kind> | grab [left|right] |
complete | cancel | endrate <x> | matinee | seek <t> [jump]]` (`surface`: what traces under the prop hit; `matinee`/`seek` probes).

## 4. The adapter's interface (what a game provides)

`SceneFacts AdapterScene()` and `sa::Game AdapterGame()` (SceneAction.cpp's top): `on` (a scene starting or held: the matinee is
looked for in its first 3 s), `held` (it holds the view in first person), `serial`, `sinceS`, `withHim` (the view with his body:
the grab and the carry need it), the held view's `frame` (the controllers' and the eyes' world places), `cut` (the dip counter).
And the scene module asks back `scene_action::Claimed()` (hold this cinematic in first person now) and `OwnsArms()` (the arms the
controllers', not the scene's animation).

- **ME2, ME3** (`SceneActionSequel.inc`): `sequel_conversation_world::Moment()` and `CutCount()`.
- **ME1** (`SceneActionLe1.inc`): no held scene (the census has no ME1 level matinee of the six gestures, research/74; the table no
  LE1 row), so nothing acts and ME1's scene modules are untouched.

## 5. Adding a kind or a game (numbered steps)

**A kind** (press, take, give, salute, handshake; research/74 section 8's table says each gesture):

1. In `tools/scene-actions.py`, give the kind's keys in `keys_of` (a press: the press key's time, no props; a take: the exchange
   or pick-up key and the prop that comes to his hand) and its world prop or target in `prop_group` (a take: the thing; a handshake:
   the other actor's hand bone, which needs a new row field).
2. Add its gesture to the core: a judgement like `AtMouth` (a press: the fingertip within 0.5 cm in of the point the animation's hand
   reaches; a salute: the fingertips within 12 cm of the brow, palm down), and its phases if they differ (a press has no carry: Offer
   to Done).
3. Its module steps in `game/SceneAction.cpp`'s switch: what Done does (the drink: nothing; the prop stays in the hand) and the end
   (`EndAtOnce`: every end is the matinee played through at once, never its frames on Shepard).
4. Tests: the core's phases in `tests/SceneActionTests.cpp`, a synthetic scene in `tests/SceneActionTableTests.py` (then
   `--write-expected`).
5. Regenerate the table (`--kinds drink,press --write`); enable rows only once one was seen in the game.

**A game**: its adapter `.inc` (the facts above from its scene module), the module's `Claimed()`/`OwnsArms()` asked by that scene
module, `scene_action::Tick` from the mod's tick for that game, its rows (`build_rows(..., games=...)`).

## 6. The pass-out: the game's black takes the view with him

Lane FPC7's booth walk (research/le2-conversations-in-world.md section 13.3): on the fourth drink the script walks Shepard 18.9 m to
a booth in half a second (0.25-0.57 m a tick) and the view stayed at the bar, though the sequels have ME1's rule that the game's
black takes the view with him (section 11.3). **Why:** the sequels read only the camera's fade (`Camera.FadeAmount`); Purgatory's
black is the script's GUI black screen (`BioSeqAct_BlackScreen`, downstream of the drink in the census record), which the sequels
never read (the code said so: "not read on the sequels yet", section 7.6), so every step was "not under the game's black".
**Fixed in the shared rule** (`game/SequelConversationWorld`, every held scene on both sequels): a post-handler on
`SFXGame.BioSeqAct_BlackScreen.Activated` counts action 0 (on) or 2 (fade to black) as the game's black from that instant (ME1's
`UnderGameBlack`, its black-screen half; log `conversation world: the script's black screen (...)`), and a walk under one black is
followed step by step under one dip (`blackFollowMs`: the dip and the log once per 1.5 s, every step followed).

## 7. In the game

ME3 stretch `20261120-195438-840-LE3-act1-le3` (fake headset, `prep.ps1 -Game LE3 -RendererPreview -BuildDir <worktree>\build-trilogy`,
`John_12_Vanguard_021024_46e6e39\Save_0090.pcsav`, the docking officer's position 3 `mevr convo pick 3`, `tools\game-watch.ps1
-UntilWorld`, Shepard at the bar `mevr instances SFXGame.SFXPawn_Player TheWorld` + `mevr setloc 0 -17549 -2078 -176700`). One drink:

```powershell
tools\le2-halcyon-run\scene-action.ps1 -Holder <you> -Game LE3 -Start 'fire:Engine.SequenceOp:Drinking.SeqAct_Teleport_0' -Mode drink `
    -Stances -Before 'mevr instances SFXGame.SFXPawn_Player TheWorld','mevr setloc 0 -17549 -2078 -176700','sleep:4'
```

It fires the start once (the moment needs 3 s on foot before it: two fires 1.5 s apart sent the second to the 3D screen, "not from the
player's own view"), reads `mevr action where`, writes `action.mevrrec` with `tools/make-action-recording.py --prop <where's prop>
--mouth <where's mouth>` and replays it with its inputs (the grip is an input), snapshots at 1.0, 3.6, 5.8 and 9.0 s of the replay.

1. **Found: ME3's scene-group matinees can't be seeked.** `Drinking.SeqAct_Interp_0` (five `SFXSceneGroup` shots) plays through the
   scene shop's native data (`SeqAct_Interp.m_pSFXSceneDataInst`): `Position` reads 0.000 throughout a playing drink and
   `SetPosition(t, ...)` returns without moving it; one `SetPosition(10)` stopped the matinee without its `Completed` output and the game
   stayed in the cinematic mode (mode 8, nothing playing; recovered with the sequence's own `BioSeqAct_BioToggleCinematicMode_1` input 1,
   `mevr activate 1 1`). `bPaused` and `PlayRate` do hold it. So the sequels never call SetPosition (`AdapterSeeks()` false): the matinee
   is played through at `PlayRate` 8 to the key by the module's own count of its time (`estimate`), then held there or played on.
2. **Found: no world view from ME3's host in a held matinee.** While the held moment's camera is still the gameplay camera in the
   cinematic mode (every moment's first 2-2.6 s until the director's camera takes over; a scene action's held matinee throughout),
   `host_view` is published with `valid = false` (records' `eyesDrawn false`, snapshot `hostView.valid false`), though the eyes show the
   held place head-tracked. The moment's frame is now built from the held place and the fresh head (life-size, no look; log
   `the host's view is no world view yet: the held frame from the held place and the fresh head`); the action falls back to the view
   anchor only without it. Before this the action's first run read the glass 1.4-1.9 m from the eyes (the anchor is the game camera's).
   Held at 0.00 s the host drew the scene **on the flat panel** (snapshot `2026-11-20_20-23-16-295-left.png`), so the offer now lets
   the matinee run until its own camera has the view or 1 s (never past 0.3 s before the hand key; ME3's director never changes the
   camera's ViewTarget, so 1 s: `the matinee held at 1.00 s (its camera never took the view)`), then holds it: the world in first
   person (`2026-11-20_20-28-03-632-left.png`), records `eyesDrawn`.
3. **Found: the bar's glass stands 1.7-1.9 m from the eyes** (`InterpActor_4` at (-17564, -2250), Shepard's place (-17549, -2078):
   the animation leans him a metre over the bar). Out of reach for a standing player, so at the offer it is slid at its own height
   along the line toward the drawn eyes until it is `bringM` (0.55 m) from them (`stood 1.90 m from the eyes (flat): brought to
   0.55 m`); a put-back goes there, the end of the action home. An owner question (section 9).
4. **The drink, end to end, clean launch** (`action-clean4-202742`, 0 findings, 11 records): offered, held at 1.00 s, the glass
   brought within reach, taken with the right hand, the mouth gesture complete (0.08 m, 40 degrees, 0.41 s), played through fast to
   6.24 s and held, the glass home once the matinee hid it, put down, played through to 8.60 s and on to its end; **the cinematic
   mode ended by itself** (game mode 0, `the cinematic mode ended after 12.9 s`). The same in `action-clean2/3` (before the bring).
   The replayed head faced away from the bar (the snapshots show the room, not the glass): a run that turns the head to the bar is
   left (`make-action-recording.py` has no `--yaw` yet).
5. **The pass-out** (section 6), seen twice (an authored fourth drink and `action-clean3`'s): the fourth drink of a series (`moment 3`, authored): `the script's black screen (BioSeqAct_BlackScreen_4,
   action 2)`, then `under the game's fade to black the script moved Shepard 21.21 m: the view goes with him`, seated at the booth, and
   back at the bar under the second black screen (`InterpGroupDirector_0.BioSeqAct_BlackScreen_0, action 0`, 0.98 m): **2 black moves,
   the view with his body all through** (FPC7's run had 18.9 m apart).

6. **Moments this lane on ME3:** 9 held (7 drinks at the bar, 2 booth walks), 1 to the 3D screen (two fires 1.5 s apart). ME2: none
   run (Kasumi's bar is in the table and enabled; its adapter is the same module).

(Points 1-4 are ACT1's: the end there was the matinee played on at its own rate after the put-down and the authored drink after B
or the timeout; ACT2 replaced both with the end at once, section 0.)

## 8. [verify]

- ME2: Kasumi's bar run by ACT2 (section 10): the end at once works; the trace under the glass hits nothing [verify why].
- B and the timeout: run by ACT2 on both sequels (section 10), each the end at once.
- What the eyes see: run by ACT2 facing the bar (section 10 point 1's snapshots); the swap to the game's glass is gone (the world
  glass stays in the hand until put down).
- ME3's host gives no world view while a held moment's camera is the gameplay camera (point 2): the moment's frame is now built from
  the held place and the head; the renderer's reason was not found (its cinematic decision in `me2_xr.cpp`).

## 9. Owner questions (ACT1's, answered 2026-11-20 night)

1. **The glass out of reach**: "placed within reach in the bar" (built by ACT2: section 3's `OfferPlace`).
2. **`offerS`**: "20 s is long enough" (kept).
3. **After the put-down**: "the scene at once ... This is a rule" (built by ACT2: section 0).

## 10. Lane ACT2 in the game (2026-11-20 night)

ME3 stretch `%LOCALAPPDATA%\MEVR\sessions\20261120-214035-140-LE3-act2-le3` (`prep.ps1 -Game LE3 -RendererPreview -BuildDir
<worktree>\build-trilogy`, John_12's `Save_0090.pcsav`; `load.ps1` timed out on the docking officer's conversation, which the save
opens into: `mevr convo pick 3`, then `tools\game-watch.ps1 -UntilWorld`). Each run is section 7's command with `-Tag`, the replay's
head turned to the prop (`scene-action.ps1 -Yaw` defaults to the prop's direction from `where`, `-Pitch 30`; `make-action-recording.py
--yaw/--pitch`, the head level while the glass is lifted). `-ShotsAt` takes an array only through `& script.ps1`, not `powershell -File`.

1. **The drink, end at once** (`action-drink2-214633`, 0 findings): offered, held at 1.00 s, the glass on the bar's front edge
   (`stood 1.38 m from the eyes (flat), on a surface at -176709: offered the surface's edge nearest the reach (1.09 m from the eyes)`),
   taken, the mouth gesture (0.04 m, 40 deg, 0.41 s), put down where it was offered, **`the matinee ended 15 ms and 1 ticks after the
   end began`**, the cinematic mode ended in the same tick, game mode 0. Snapshots (`%LOCALAPPDATA%\MEVR\snapshots`):
   `2026-11-20_21-46-52-180-left.png` the glass on the bar's edge in view (offer), `21-46-54-182` the glass in Shepard's right hand
   (held), `21-46-55-665` the arm raised to the mouth (done; the glass at the lips is out of a level view), `21-46-58-977` the game
   back on foot, the glass on the bar where it was put, the hands the player's, nothing of the matinee shown.
2. **The timeout** (`action-timeout1-214820`): 20 s without a grab, `the scene ends at once (no drink: no grab in offerS)`, 1 tick
   (16 ms), on foot (`2026-11-20_21-49-00-042`).
3. **B** (`action-bcancel1-214917`, replayed B with its inputs, `-Mode reach -BAt 5`): taken, B, the glass put down where it was
   offered, the end at once (2 ticks, 31 ms).
4. **The game counts the drink on B and on the timeout.** The matinee can't be ended without `Completed` safely on ME3 (section 7
   point 1), and its own end is what counts the drink: the third ended matinee of this stretch (a drink, a timeout, a B) was the
   knock-out: `the script's black screen (BioSeqAct_BlackScreen_4, action 2)` 6 ms after B's end, then **the view went with him 21.21 m
   to the booth under the game's black and back 0.98 m to the bar under the second black screen** (2 black moves, the cinematic mode
   ended after 29.8 s). Whether a refused drink should count is an owner question (section 11).
5. **The bar's edge is out of an arm's reach on ME3.** Shepard's mark is 1.0 m back from the bar's front edge (his authored drink
   leans him over it): the nearest surface point is 1.08-1.09 m from the eyes. A standing player steps forward (the view stays with his
   body: `withHim` is his pawn's place, and the body follows the head). An owner question (section 11).

ME2 stretch `20261120-215115-814-LE2-act2-le2` (John_12's `Save_0036.pcsav`; `scene-action.ps1 -Game LE2 -Start
'fire:Engine.SequenceOp:Drinks.SeqAct_Interp_3' -Before 'mevr instances Engine.SequenceOp
Drinks.BioSeqAct_BioToggleCinematicMode_0','mevr activate 0 0'`: the matinee must start within 3 s of the cinematic mode, and needs
about 2 s after the toggle to play at all; by hand, two console calls 1.2-1.9 s apart started nothing).

1. **The end at once works on ME2** (a normal UE3 matinee): the first fire (`action-kdrink1`) walked nothing, held at 0.00 s, timed
   out, ended in 1 tick, the view joined Shepard 15 m away under a dip; the drink (`action-kdrink2`): taken, the gesture, put down,
   1 tick, the cinematic mode ended in the same tick; the timeout (`action-ktimeout1`) and B (`action-kb1`, replayed): 1 tick each.
2. **No surface under Kasumi's glass**: every trace from our calls returned nothing there, world only or with actors, from the glass
   or from the player's pawn, even straight down under the pawn standing on the deck (`mevr action surface`, logged at the offer).
   So the glass stays where it stands, 2.2 m from the eyes (`not moved (no surface found under it)`). Why ME2's `Actor.Trace` hits
   nothing on the Normandy's crew deck is not found [verify]; Le2Traversal's floor trace is the same call.
3. **The matinee's first frame leans Shepard over the bar** (`2026-11-20_21-54-33-727-left.png`: the view 1.2 m behind and above his
   head, his back and the bar below; the head drive's `his drawn head 1.20 m from the eyes` all through, FPC8's section 14.5 point 3).
   Held at 0.1 s, the body the player sees is the matinee's pose: the rule's conflict on ME2, left to the audit lane (section 0).

Moments this lane: ME3 4 held (3 drinks at the bar, of which the third the knock-out with its booth walk under the game's black),
0 to the 3D screen; ME2 8 held (Kasumi's bar; the first with the walk to the bar; one started by hand 3.4 s after the
cinematic mode was past the claim's 3 s and played its authored drink, the rule's conflict again), 0 to the 3D screen.

## 11. Owner questions (ACT2)

1. **The bar out of reach on ME3** (section 10 point 5): the glass is on the bar's front edge, 1.08 m from the eyes. (a) keep: the
   player steps up to it (recommended: nothing moves the player); (b) the view moves to the bar's edge under a dip at the offer (moves
   the player unasked); (c) the glass floats at 0.5 m (ACT1's, rejected).
2. **A refused drink counts** (B or the timeout, section 10 point 4): (a) keep: the matinee's own end counts it, as the game's own
   end always does (recommended: ending a scene-group matinee without `Completed` left ME3 stuck in the cinematic mode); (b) find the
   drink counter's plot variable and put it back after a refused drink (more engine writes, per scene).
