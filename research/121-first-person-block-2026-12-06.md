<!-- SPDX-License-Identifier: MIT -->
# 121. The second first-person block (2026-12-06): what moved, by cause, and what the next block needs

The block of `docs/first-person-quality-block-plan.md` (the owner's "Yes, run it", 2026-12-05; quality first on all three
games), run from 01:21 to 07:20 on 2026-12-06 (6 of its 16 hours) and ended early on purpose: the scenes the runner reaches are close to
saturated, and what is left is the owner's decisions and scenes the runner cannot reach (section 7). The time and every problem
are in the session ledger (`block-20261206.jsonl`, in `scratch/session-ledger` then, `%LOCALAPPDATA%/MEVR/session-ledger` since
2026-12-12; `tools/session-ledger.py report`).

## Headline: the board by cause

The board (`tools/scene-scoreboard.py`, by distinct scene since 2026-11-28; **playable**: a play with no ABSOLUTE finding and no
severity 3; **clean**: playable and no composition finding) moved from **66 to 69 playable** and **59 to 64 clean** of 72 judged
scenes. Split by cause: the baseline reproduces exactly with the baseline's judge (`d5cb16d4`) on the records up to the block's
start; today's judge on those same records gives the judge's share; tonight's plays give the rest.

| Step | Fixed in the mod | Judge corrected | Not reproduced | The scoreboard's own fix |
|---|---|---|---|---|
| Playable 66 -> 69 (+3) | 1: ME3 prologue's `SeqAct_Interp_40` (`4d69d1a7`, the origin-parked pawn; 1 play) | 1: ME2 Tali's return moment (`54de8ae2`, a stale head readout) | 1: ME1 Kirrahe (a fresh play, no change) | 0 |
| Clean 59 -> 64 (+5) | 2: ME2 hideout return and ME3 `SeqAct_Interp_40` (both `4d69d1a7`) | 3: ME2 Tali's return (the same); ME2 `cithub_first_time` and ME3 refugee leader (the in-a-line rules `a0730777`, `f991f867`: old plays whose only finding was in-a-line) | 0 | 0 (`918d66da` moves only the light markers) |

**The mod's share: one rule (`4d69d1a7`, ME1's parking rule on the sequels) made 2 scenes clean, 1 of them playable.** The ME3
refugee leader's own mod fix (`e3ad42e3`, too-close) is real (closest 0.37 to 0.45 m in 7 plays before, 0.70 m and clean in 3
plays after), but the board already counted the scene clean through the judge, so it is not credited to the mod. Per game:
ME1 +1 playable (not reproduced); ME2 +1 playable (judge), +3 clean (2 judge, 1 mod); ME3 +1 playable (mod), +2 clean (1 mod,
1 judge).

The board covers 72 judged scenes of about 1,650 conversation-mode scenes (ME1 309, ME2 581, ME3 757): it is what the runner
reaches, not the games.

## 1. What changed in the mod, and how far each is verified

| Commit | What | Key | Verified |
|---|---|---|---|
| `59adef8e`, `d5e302bc` | The level's light on everyone in a scene held in the world and on foot after (the owner, 2026-12-06), the release settle at a moment's end | on (a fix of `worldLighting = 0`) | ME2: relit 0 of 4 scenes with it against 4 of 4 with the director's light; the end-of-moment flash 0 of 2. ME3: 0 of 651 records in custom light. ME1: see section 3 |
| `e3ad42e3` | The walk's clearance on a tick with no drawn eyes judges at the held view plus the head's last offset (all three games) | on | ME3 refugee leader: 3 clean plays, closest 0.70 m (7 plays before at 0.37 to 0.45 m) |
| `85cedcf9` | Circle walks keep the eyes' clearance on the way, not only where they end | on | Unit-tested; not exercised in the game (detour 0 in 2 ME2 plays: the walks stalled short) |
| `4d69d1a7` | The sequels never take Shepard's pawn parked at the world's origin as a place (ME1's parking rule): the moment's end, the conversation's opening, the on-foot capture, the scene's want | on | ME2 hideout return: 0 of 6 scenes with a finding in 3 plays (before, every play: hands-off sev 3, too-close sev 2, squad-behind); Liara's first intro by log only (the parked path didn't fire); ME3 prologue's `SeqAct_Interp_40` clean in 1 play (before: hands-off sev 3); the prologue's conversations fail on other faults (section 4) |
| `febd68c7` | The hide hold: a scene person the script hides in the player's sight is held until out of sight | `[Cinematics] worldExitHides`, off | Built, unverified (ME2 `omghub_greeter_c`, 1 scene; the prologue's run never reached the walk's end) |
| `01e66312` | The squadmate you talk to steps out of your clearance | `worldSquadOwnerClear`, off | A/B: fires 2 of 2 on the hideout but the floor check refuses the step back; too-close unchanged. Moot after `4d69d1a7` (the hideout's too-close was the parked pawn) |
| `184c3b37` | ME1's stance records carry each person's light | on | ME1's people answer null (section 3) |

## 2. Judge and runner corrections (their own column)

- `54de8ae2`: a stale head readout is not judged (Tali's return: Shepard's head bone 178 m from his pawn at the moment's end).
- `a0730777`, `f991f867`: in-a-line judged among the people when the player walked off his place, and a silent bystander beyond
  the circle's reach is not of the group (in-a-line 9 to 5 scenes). **Not proven by eye**: no eye sheet was taken for either.
- `af25769f`: a hand that hand contact held at a wall counts only past its hold. Verified 06:14 on ME2's Veetor door at
  `184c3b37`: the records carry `heldOffM`; the right hand 0.44 m off its grip, 0.42 m of it held, judges 0.02 m; no hands-off.
- `c226dd58`, `918d66da`: the scoreboard's light markers by membership, and a person's light of null (ME1 since `184c3b37`)
  neither crashes the board nor counts as read (the ledger read the board as 0 from 05:59 until the fix).
- `d8e5e152`: `scene-check.ps1` refuses an unknown switch (one had run the default, a game run).

## 3. Lighting coverage per game

- **ME2**: no person in custom light since the rule (02:20), outside the director's-light arms of the A/B.
- **ME3**: 0 of 651 records in custom light; the scenes' tracks don't reach the fields (R14: the rig is visible on the light
  environment).
- **ME1**: unreadable by the reflection (no `BioDynamicLightEnvironmentComponent` in a person's components, nor on the mesh's
  `LightEnvironment`; likely the plain `DynamicLightEnvironmentComponent`, which has no key, fill or rim to relight [verify]).
  The cheaper check answered it: **no director relight seen (sheet)**. Left eye's world image, the same person held in the
  scene and after it: Avina's keeper (Citadel) and Opold (Noveria) lit the same. No component probe.

## 4. The ME3 prologue (`proear_elevator_v`, `proear_trial_m`, its `SeqAct_Interp_40`)

The board's only ME3 unplayable scenes (person-not-drawn, look-at-body, eyes-off-body, hands-off), last played 12-05 before
`4d69d1a7`; the origin-parked class. One try with a 20-minute hard stop at `184c3b37`:

- **Reached on the second attempt.** `load.ps1` gives up at the prologue's chained wheels (game mode 7, "no observed identity
  transition ... still at a conversation wheel"); the first attempt (and the block's earlier one at 03:56) ended there. The
  second caught the give-up and kept watching, a reply at every wheel: the prologue played on by itself, 40+ records.
- **`SeqAct_Interp_40`: clean** (36 records; before: hands-off severity 3 with Shepard's pawn parked at the origin). Mod-fixed by
  `4d69d1a7`, 1 play.
- **`proear_elevator_v`: still unplayable**, now for other faults: a stunt actor in sight not drawn for 1.6 s (person-not-drawn);
  Shepard's drawn head up to 3.65 m from the eyes in 24 records of the walk-in (eyes-off-body). Its look-at-body is gone.
- **`proear_trial_m`: still unplayable**: two stunt actors of the hearing in sight not drawn for 13.2 s and 43.9 s; at its end a
  look at Shepard's body (his head 0.67 m from the eyes) and the eyes 0.67 m off the body.
- `proear_walk2trial_m`: eyes-off-body at 0.34 m (an ABSOLUTE rule) in its play.
- Not the origin-parked class: a new set of faults in one place (the hearing's crowd of stunt actors and the elevator's walk-in),
  3 scenes, parked for the next block (section 7). Reaching it needs the caught load (the script is `proear-verify2.ps1`'s
  pattern: `load.ps1` in its own try, the watch kept).

## 5. Artifacts and withdrawn work

- **A stuck conversation camera after an early end (ME1, Opold)**: the runner's `mevr convo end` (BioWorldInfo.
  EndCurrentConversation, mid-line) left the camera in the conversation's, letterboxed behind Shepard, on foot until the next
  level (Avina's same end came back in 0.24 s). **A player route via Thespian, unmeasured**: Thespian's refused-queue fallback
  calls the same end (headset checklist, Thespian mode). For measurement: on-foot frames only after a natural end.
- **Samara (ME2 `normw_starter_h`)**: no severity 3 in her 3 plays. The person-not-drawn rows first counted for her were the
  next moment's (Tali's return), a grep misattribution.
- **A judge skip for people who "arrived" at a moment's end** (Jacob and Miranda, Tali's return): drafted and withdrawn
  unlanded. research/119 section 5.2 reverted the same skip (`505f88c2`): the pop-in is real. It stays the owner's (a/b/c).
- **The reach chain is gone**: `scratch/scene-reach`, `scene-ledger` and `cutscene` were removed by a drive cleanup between
  12-05 20:33 and 12-06 01:20; ME2's and ME3's proven pools read 0 for the whole block (ME2 3 by its end). The sweep samples
  only proven scenes, so the block's runs went through `scene-reach.ps1` by key. The stance records were intact.

## 6. What is left on the board (8 of 72)

| Game | Scene | State | Its finding | Whose |
|---|---|---|---|---|
| ME3 | `proear_elevator_v`, `proear_trial_m` | unplayable | stunt actors in sight not drawn; Shepard's body off the eyes in the elevator's walk-in; a look at his body at the hearing's end | ours, one place; section 4 |
| ME2 | `omghub_greeter_c` | unplayable | vanished-in-view (the script hides a person in sight) | ours, the hide hold behind a key |
| ME2 | `procer_wilson_intro_d` | not clean | face-off-you, 9 of 9 plays | the owner's: people who can't turn |
| ME2 | `twrhub_main_contact_d` | not clean | face-off-you (seated; the game's look turns away) | likely real, 1 scene |
| ME2 | `omghub_shisk_d` | not clean | too-close, 1 play | 1 scene |
| ME1 | `jug20_sal_captainkirrahe` | not clean | face-off-you sev 1, a staged mark | the scene's |
| ME1 | `nor10_oculon_approach` | not clean | face-off-you and in-a-line, 3 plays | open, 1 scene |

No general class of ours with 3 or more reachable scenes is left apart from the ME3 prologue's (one place, 3 scenes counting
`proear_walk2trial_m`); composition classes have mixed causes (the gate's R1).

## 7. What the next block needs, ranked by the scenes behind it

| Work | Distinct scenes behind it | Needs |
|---|---|---|
| ME3's no-track cutscenes (`worldWatch`) | ME3 546, ME2 166, ME1 58 | the owner's yes to the lever (watched from where the player stands), then reach: cutscenes started by A or the trigger only |
| The presence table's scenes (`worldNoPlace = presence`, the vantage) | ME3 156, ME2 109 | the owner's choice among the vantage options A to D (research/119 section 4), then reach |
| Reaching scenes in their place in the game | ME2 581 and ME3 757 conversation scenes against 30 and 15 judged | saves along the story or the plot set before a start (block plan section 5), and the reach chain rebuilt (`scene-reach.py` routes, the scene ledger, the census) |
| ME3's prologue: the hearing's stunt actors not drawn, the elevator's body off the eyes | 3 (`proear_elevator_v`, `proear_trial_m`, `proear_walk2trial_m`): every ME3 player's first scenes | ours; reached by the caught load (section 4) |
| People who can't turn (face-off-you) | about 5 (Wilson, Avina, Thane, Samara, Benezia) | the owner's rule |
| The moment-end pop-in (Tali's return: Jacob and Miranda undrawn in sight at its end) | 1 on the board (26 of 29 plays) | the owner's a, b or c (research/119 section 5.2) |
| The provisional body base | every first scene after a load | the owner's yes (the decision pack, 2026-12-06) |
| `worldSquadOwnerClear` | 1 (moot after `4d69d1a7`) | drop it, or the owner's yes |

## 8. Not done in the block

- The walk-in count (phase 5) and the vantage's option C: not measured. The routes went with the reach chain (section 5).
- Eye sheets for the judge rules `a0730777` and `f991f867`: none; both stand as unproven by eye.
- Lazarus: its fixture's base save is gone from the career; not played.

## 9. The gate

At `3c7fc32c` (no C++ change since `184c3b37`):

- **Builds and checks**: `build-trilogy`, `build-mono` and `build` build; ctest 113 of 114 (the one failure, `mevr-parity-ledger`,
  is the "seams" of another session's uncommitted `src/halcyon/le1/mevr_bridge.h`, not this block's); `check-spdx`, `check-okf`,
  `check-claude-md` pass.
- **`tools/scene-check.ps1`, every game's whole set** (06:34 to 07:19; ME1 16.8 min, ME2 9.1, ME3 18.6): every scene played and
  judged clean except ME2's Tali's-return moment end (the owner's pop-in) and severity-2 notes. Its four flags against the
  baselines, sorted before counting:

| Game | Flag | Verdict |
|---|---|---|
| ME1 | `moment_PlayerBecomesSpectre`: Shepard's head from the eyes None -> 0.14 m (2 of 2) | a reading the baseline lacked; under eyes-off-body's 0.3 m: not a fault |
| ME1 | `sta30_girard`: new pose-jump (1 of 2; 2 jumps, head 10 to 12 cm) | the first in 7 plays of the scene; 1 play, severity 2: open, not attributed |
| ME2 | `procer_vixen_intro_d`: new pose-jump (2 of 2; Wilson, 12 to 14 cm) | not new: 18 of 88 plays since 11-29; the baseline's plays missed it |
| ME3 | `citdoc_vengeance_sommers_d`: no look meant for the player any more (2 of 2; both clean) | not new: 0 such looks in 5 of 8 plays before the block (the lines the wheel takes) |

No regression attributable to the block. The baselines were not rewritten (`-WriteBaseline` plays every play of every set: for
the next block, after the owner's decisions move the scenes).

## 10. Headset checklist

- Thespian mode: the stuck conversation camera after a reply the game refuses (a player route, unmeasured).
- The lines of research/119 section 6 stand (the vantage walk, the provisional body).
