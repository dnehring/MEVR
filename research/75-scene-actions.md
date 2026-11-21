<!-- SPDX-License-Identifier: MIT -->
# 75. Scene actions: the player performs Shepard's scripted hand action

The owner, 2026-11-20 night, of ME3's Purgatory drink: "We see it physically in front of us. We pick it up ourselves through the
model. There's no animation. We pull the drink up to our lips, all in VR. And then [if the drink is the one that knocks Shepard out]
the screen fades to black and we pass out." Then: "Yes please. This will be a part of a core rule set. For things like actions, we
should try and build an interaction system to allow this to scale."

Lane ACT1 built the system (a shared core, a generated table, one game module with a per-game adapter), Purgatory's drink its first
scene and ME2's Kasumi bar its second. It runs only where first person in scenes is on (`[Cinematics] conversations = world`, the
experimental option, off by default). This note is the design and the guide to adding a kind or a game; what was seen in the game is
section 7.

## 1. The pieces

| Piece | File | What it does |
|---|---|---|
| The table | `src/core/vr/SceneActionTable.inc` (generated), `tools/scene-actions.py` | one row per scene: game, level package, the matinee's path, kind, enabled, confidence, the world prop's group, the hand props, the keys |
| The core | `src/core/vr/SceneAction.{hpp,cpp}` (MIT, pure) | the lookup (`Find`), the phases (`Begin`, `Advance`, `Force*`), the gesture (`AtMouth`), which phases own the arms and hold the matinee |
| The module | `src/game/SceneAction.{hpp,cpp}` | finds the playing matinee, holds it, carries the prop, plays the matinee to its keys, puts everything back |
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
| Offer | `Begin` (the claim) | the matinee runs until its own camera has the view or 1 s (never past `handStart - 0.3`), then is held (`SeqAct_Interp.bPaused`; section 7 point 2), the prop brought within `bringM` of the eyes, the arms the controllers' | a grip squeezed (an edge, hysteresis 0.6/0.35) within `grabM` of the prop with the view with him: **Grabbed**; B or `offerS` without a grab: **Cancelled** |
| Held | Grabbed (a click; a tick on entering range before) | the world prop carried on the hand that took it (its transform in the hand's frame at the grab, the drawn wrist else the controller), `SetLocation`/`SetRotation` each tick | let go away from the mouth or the view leaving him: **PutBack** (the prop home, back to Offer); the prop within `mouthM` of the mouth (the drawn eyes' midpoint 8 cm down the head's up), its up axis tipped at least `tiltDeg` toward the face (`-forward`), for `holdS`: **Drunk**; B: Cancelled |
| Done | Drunk (a pulse) | the right hand: the matinee played through to `effect + 0.02` (fast, `PlayRate` 8, by the module's own count of its time; `SetPosition` only where the adapter says it works, never on the sequels: section 7 point 1): the keys between fire, its own glass equipped and emptied, the bar's glass hidden by its visibility track and then sent home; the left hand: the world prop stays in it | let go, B, or `drunkS` held: **PutDown** |
| Finished | PutDown | the matinee played through to `putDown + 0.05` (the hand prop unequipped; the left hand's effect fires here too) and resumed: everything after it is the game's own (the drink count, the cinematic mode's end, the knock-out drink's black screen and booth) | the matinee ends |
| Cancelled | B, the timeout | the prop home, the matinee resumed where it was held: the authored animation plays (lanes FPC7 and FPC8's) | the matinee ends |
| (Ended) | the scene gone under the action (a load, a screen, the world mode or the setting off, a dip that ends the moment) | whatever is still there put back: the prop home, the matinee resumed | |

Under a dip from black (0.4 s after the scene's cut counter changes) nothing is judged or timed. The arms are the controllers' in
Offer, Held, Done and Finished (`OwnsArms`); the matinee is held in Offer, Held and Done (`HoldsMatinee`). While an action is in
Offer, Held or Done the scene module holds the cinematic in first person at once (`Claimed()`): held, the matinee never moves
Shepard, so the moment's usual trigger (a move track walking him) would never come.

Settings (`[SceneActions]` in the settings file; starting values, the owner's to tune): `on` 1, `grabM` 0.10, `mouthM` 0.12,
`tiltDeg` 15, `holdS` 0.4, `offerS` 20 (0 never), `drunkS` 15 (0 never), `bringM` 0.55 (0 never). Logs `scene action:`. Snapshot block `"mod"."sceneAction"`,
records' `player.sceneAction` (phase, the hand, each hand's distance to the prop, the prop's to the mouth, the tilt, the matinee's
place). Console `mevr action [status | on | off | auto | table [all] | offer <kind> | grab [left|right] | complete | cancel]`.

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
3. Its module steps in `game/SceneAction.cpp`'s switch: what Done plays (`PlayTo(row.effect)`) and what PutDown plays.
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

## 8. [verify]

- ME2: Kasumi's bar in the game (whether `SetPosition` works there: the adapter never calls it on the sequels; the fast play-through
  is used on both).
- B in the game (the core's tests cover it; not replayed: `make-action-recording.py --b-at`), the offer's timeout (seen once,
  `action-drink2`: 20 s, the authored drink then played and ended).
- What the eyes see: the glass in front, in the hand, the swap to the game's own glass at the sip (a run facing the bar).
- ME3's host gives no world view while a held moment's camera is the gameplay camera (point 2): the moment's frame is now built from
  the held place and the head; the renderer's reason was not found (its cinematic decision in `me2_xr.cpp`).

## 9. Owner questions

1. **The glass out of reach** (point 3): bring it to 0.55 m from the eyes at the offer (built, `bringM`), or leave it where the scene
   has it (the player leans or steps up with the stick), or move the player's view to the bar's edge under a dip.
2. **`offerS`** (20 s, then the authored drink plays): the owner said nothing about a timeout.
3. **After the put-down** the rest of the matinee plays (the head-up exit, about 2 s) with the arms the player's: keep, or end it at
   once.
