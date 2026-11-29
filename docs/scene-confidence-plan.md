<!-- SPDX-License-Identifier: MIT -->
# Confidence in the first-person scenes: the plan (2026-11-28)

The owner asked (2026-11-28): "What else would be necessary to build out our confidence?", then: "Yes, start both lanes and be
sure to document the approach and commit that." This is that approach. It applies to the first-person conversations and scripted
moments held in the world on all three games (T49, ledger row G36). The tools it builds on are in research/96 (ME2's audit),
research/97 (ME3's audit and walking) and research/98 (the scene ledger: predictor, per-scene tables, calibration).

## Where confidence stands (2026-11-28, main dc13cb77)

| Measure | ME1 | ME2 | ME3 |
|---|---|---|---|
| Scenes shown in the world (census) | 296 | 407 | 479 |
| Scenes ever played and judged | 27 | 4 | 8 |
| Predicted share with any finding (research/98 section 4) | 14% | 15% | 17% (understated: untagged stunt actors) |

What the predictor can be trusted on (research/98 section 5):
- **Trusted:** Shepard's mark (exact), the people's places at the opening (69-95% within 1.5 m).
- **Not yet:** where the player engages; the composition rules (too-close, speaker-hidden, in-a-line), which come from what
  happens after the opening.

## The gaps

1. **Too few plays, and one play proves little.** Run-time-only findings (face-off-you, eyes-off-body) show in about a quarter of
   a scene's plays and not in others.
2. **Scenes no script reaches.** No conversation with a black screen, a moving ride or a seat has been held by script; no
   continuous walk-and-talk; no mark past 4 m; ME3's `proear_anderson_debris_m` would not start from its action.
3. **Starts that aren't a player's.** Runner fixtures teleport the player; the engage-place prediction was right 27% of the time
   on ME2.
4. **Rules nothing proves.** No audit rule catches the walk guard failing (through a wall or closed door, off a ledge, across a
   trigger the script listens to), and not every rule has a canary (a deliberately broken run that shows it fires).
5. **The predictor's blind spots.** No wall trace, narrow passages or nav-graph region check; no model of where the game's AI
   walkers stop (the short stop of research/96 section 6); ME3's crowds untagged.
6. **Feel.** Natural or fidgety, comfortable or not: only the headset judges that.
7. **ME1 has drifted.** It lacks the sequels' walking rule, the walk-in ring and the stalled-walker fix.
8. **Cost and stability.** The per-scene live audit and the circle's walk-on run every tick of a held scene; neither has been
   timed or soaked.

## The steps, in order

| # | Step | Check that closes it | Lane |
|---|---|---|---|
| 1 | **Any scene on demand.** From the census facts of a scene (its level, the action that starts it, its owner's place, Shepard's mark), the runner loads the level, puts the player where a player would come from (the nav graph's path from the level's entry or a door to the use spot) and walks him up with the stick, then presses A. One command for any ledger row. | A sample of every kind on each sequel starts by the command alone, including one with a black screen, a ride, a seat and a walk-and-talk | REACH1: built, partly met (below) |
| 2 | **Rules for the walk guard, and a canary for every rule.** New audit rules for a walk through a wall or closed door, off a ledge and across a scripted trigger; a canary per `tools/scene_audit.py` rule that lacks one. | Each rule fires on its canary and stays quiet on the regression sets' baselines | RULES1: **done on the sequels** (2026-11-29, research/98 section 10): `walk-through-wall`, `walk-off-ledge`, `walk-across-trigger` from the walk's own audit; `tools/scene-audit-canaries.ps1` and its table; every rule with a canary fired (ME2 11 of 21, ME3 4, ME1 6 by its earlier runs), the rest named with why; quiet on ME2's set and ME3's sample. Left: ME1 (its batch), `person-not-drawn` blind on ME3 |
| 3 | **Repeated sampled runs.** The ledger's play-next list, every kind and risk class sampled, 3-5 runs each, unattended, one game at a time. | Observed failure rates per kind with their plays counted; the predictor recalibrated (research/98 section 5) | after step 1 |
| 4 | **A short headset pass.** Six to eight scenes, one per kind, one verdict each; the session's logs (`tools/conversation-session.py --game ...`) name what the owner flags. | The owner's verdicts recorded per kind | the owner |
| 5 | **ME1 batch.** The walking rule, the walk-in ring and the stalled-walker fix on ME1, judged by ME1's regression set. | ME1's set against its baseline, the switches both ways | the owner's yes first |
| 6 | **Cost and soak.** Frame timing in held scenes (the skill `perf-measurement`), and a long run through many scenes without a fault. | Frame time unchanged within noise; no crash or stand-down | later |

## Step 1's state (lane REACH1, 2026-11-28)

Built: `tools/scene-reach.py` (a route per ledger row) and `tools/scene-reach.ps1 -Game LE2|LE3 -Scene <key>` (the run), research/99.
Run on the fake headset (2026-11-28/29): **ME2 7 of 18 scenes started, ME3 8 of 17**, each held in the world first person; framed
and stage scenes of both sequels started, none of the walks, free and remote kinds the machine's saves reach. Of the named targets:
a black screen (ME2's Lazarus shuttle, ME3's `citprs_kidnapped_d`) and a seat (the same shuttle; ME3's `citwrd_rp1_aria_d`) were
started and held; **no moving ride and no continuous walk-and-talk** was reached on either game, ME3's `proear_anderson_debris_m`
included (its level part streams only as the prologue is played: no save of the machine's stands in it). The failure classes
(not-streamed, not-started by the plot, approach-blocked where the level has no navigation, no-route) and what would move each:
research/99 sections 6 and 8. **Not done for step 1's check:** the ride and the walk-and-talk need a save or fixture inside those
scenes' level parts (an owner's prologue save; ME2's Lazarus fixtures are the model). Step 3 can start with what is reachable:
`tools/scene-reach.ps1 -Scene` per row, 3-5 runs each.

## The pass target (proposed; the owner sets it)

Per game: every kind of scene the census holds in the world has at least 10 plays, under 5% of them with a finding that isn't
excused by its baseline, and no kind unplayed. The predictor is trusted for a rule only where its hit rate and false-alarm rate
were measured on at least 10 played scenes.

## Rules that apply throughout

ME2 and ME3 continue ME1 (one shared core, per-game adapters); new player-facing behaviour goes to the owner as options first;
first person on the sequels stays experimental and off by default; game data (scans, tables, records, logs) stays in `scratch\`;
one game run at a time (`tools/le2-halcyon-run/run-lock.ps1`); sampled runs, never sweeps.
