<!-- SPDX-License-Identifier: MIT -->
# 114. The scene sweep: a sampled audit of first-person scenes, unattended

2026-12-03, the dialogue tuning session. The owner asked for the tools that take first-person dialogue to feature complete, then for
all of them built, with one condition: "when it's running, you don't actually have to have an agent driving this. It would actually
be mostly scripted. So when you can just do an audit of a sampled percentage, you can run those as hopefully as quickly as possible."
This note is the sweep: the sample, the runner, the judge, repeat plays, the seats. Its companions: the two-eye check
(research/112, `tools/eye-pair-check.py`) and the headset tour (research/113, `tools/headset-tour.ps1`).

## 1. Why a sample, and what it estimates

Every game has hundreds of first-person scenes (the scene ledger, research/98: ME1 296 shown in the world, ME2 407 with a route, ME3
479). A play costs about 4.5 minutes on ME2 and ME3 (2026-12-03: the load, the route, the walk up, the scene at `-Seconds 45`, its
end; 5.3 with the whole walk) and about 2 on ME1. Playing everything is days of the one game. A stratified sample answers the
question the owner asks ("how close is it?") with numbers: per kind, the share of plays with a finding of severity 2 or more, a 95%
interval (Wilson's), and the scenes of that kind in the whole game it stands for. The audit sets (research/96, 97; ME1's
tools/conversation-audit-set.json) stay the regression gate; the sweep finds what they don't cover.

## 2. The sample (`tools/scene-sweep.py sample`)

1. **Candidates** are the scenes a runner can start. ME2, ME3: the scene-reach routes (`scratch/scene-reach/<game>/routes.jsonl`,
   tools/scene-reach.py routes): an arrival, a place to stand, not refused; a scene whose last reach run failed (`not-streamed`,
   `approach-blocked`, `load-failed`, `no-route`, `refused`) is left out unless `--retry`, so a sweep doesn't spend its time on the
   runner's known failures. ME1: the conversation sweep's plan (`%LOCALAPPDATA%\MEVR\sweep\plan.json`, research/69 "The sweep:
   plan"), its `smoke` scenes (the set pieces go to the 3D screen; the barks are not conversations).
2. **Strata**: each candidate is in its kind's stratum (the census's: framed, stage, free, walks, remote) and in each hold stratum it
   has (`seat`, `ride`, `black`, `pace`, `far`: the scene ledger's holds). ME1's ledger has no holds, so `SEATS` names ME1's seated
   scenes: the dancer's seat at Chora's Den (`sta60_stripperseat`, which the plan files with the set pieces though the owner played it
   in the world, research/76 section 12) and Wrex at Fist's (`sta60_wrex_at_fists`, where the seat rule ran, research/76 section 11).
   This is how every sweep covers seats: open issue 2 of docs/knowledge/first-person-dialogue/open-issues.md ("the sequels' seated
   held view was never reached; a seat fixture per game") becomes a stratum every sweep samples, ME2's 17 and ME3's 33 seated
   routes included, instead of a fixture per scene.
3. **Quota**: `--percent` of a stratum's candidates, rounded up, at least `--min` (1).
4. **Order**: the strata are filled round by round, the hold strata and the smallest first, one scene each a round, so a time budget
   (`--hours` per game; the driver's default 1) that runs out still leaves every stratum its first scenes. A scene picked for a hold
   counts toward its kind.
5. **The pick** inside a stratum: random (`--seed`; the driver's default is today's date, so a day's reruns pick the same scenes),
   weighted toward the ledger's predicted risk (`1 + risk`) and toward scenes never played (`+2`).
6. **Cost**: `PLAY_MIN` per play (ME1 2.0, ME2 and ME3 4.5) plus ME1's `LEVEL_MIN` 1.5 per level opened; the sample is cut into
   stretches of at most `STRETCH_BUDGET_MIN` (48) minutes (ME1 whole levels, so a level opens once), each costing `STRETCH_MIN` (5)
   more for the prep, launch and restore.

With the defaults (5%, an hour a game) on 2026-12-03's data: ME1 15 scenes (one seat), ME2 13, ME3 13, every hold stratum present;
about 3 hours of the game in five stretches.

## 3. The runner (`tools/scene-sweep.ps1`)

Per game, in the order ME1, ME2, ME3:

- **ME2, ME3**: in a loop until the sample is played: `run-lock.ps1 -Take -Wait` (it waits for another session's run), `prep.ps1
  -Tag scene-sweep`, `launch.ps1`, then one `tools/scene-reach.ps1 -NoPrep -Scene <key> -Plays N -ApproachM 10 -RunId <sweep>` per
  scene. Before each: the lock still ours, `Lock-Room` (the hard cap at least `6 * plays + 2` minutes away), the game still running;
  after each: `Lock-Progress` (run-lock.ps1 -Extend: the deadline 15 minutes on, never past the hour). `finish.ps1` in a `finally`.
  A stretch that played nothing twice in a row ends the game's part; what was not played is in `run.json` (`notPlayed`).
- **ME1**: per stretch a run script for `tools/fake-headset-session.ps1 -IgnoreSlot` (which deploys build-mono unless `-NoDeploy`,
  backs up and restores the saves, inis and installed build): the stance records on (`mevr convo stances on`), then per level and
  play `tools/conversation-sweep.ps1 -Plan plan-le1.json -Maps <level> -Out le1-p<play> -Seed <play>` (another seed, other replies)
  while `Lock-Room` allows, `Lock-Progress` after each; the lock taken around the session (the session doesn't take it).
- **The walk up, shorter** (`scene-reach.ps1 -ApproachM <m>`): a route that starts by putting the player at its first point (a door
  marker, a node) puts him `m` metres before the place he starts the scene from, on the same path, and walks the rest; a walk from
  where the arrival left him (`from: here`, the level streams on the way) is walked whole. The opening the rules judge (the walk-in,
  where the player engages) is the same; the minute of walking across the level is not.
- `tools/le2-halcyon-run/lock-budget.ps1` holds the lock arithmetic (`Lock-MinutesLeft`, `Lock-Room`, `Lock-Progress`); the audit
  sets' runners use it too.

## 4. The judge (`tools/scene-sweep.py report`)

Inputs: `run.json` (each game's window), `sample-<game>.json`, ME2/ME3 the scene-reach results with `run` = the sweep's id (each
play's `since` and `when`, its `outcome`, `world`, `folder`), ME1 `le1-p<play>\results.jsonl`, the stance records in each game's
window (`%LOCALAPPDATA%\MEVR\stances`), judged by `scene_audit.findings`, and the eye checks (`eyes.json`). A play's records are the
scene groups (scene_audit.group) inside the play's window whose conversation is the scene (`bare()`: no game, no package, no
`_dlg`/`_d`); ME1's in play order per conversation.

`report.md`, per game: the sample's size; per kind and hold the plays judged, the plays with a severity 2+ finding, the interval, the
scenes it stands for (share times the kind's population in the ledger), the previous sweep's share beside it; per rule the plays and
scenes; the scenes whose findings varied between plays; the plays not started with the runner's reason (kept apart: a reach failure
is the runner's, not the mod's scene); the eye checks; the seated plays. `summary.json` (the numbers the next sweep compares with),
`tour-candidates.json` (per game and kind a clean scene in the world, "does the owner agree?", and the three worst, "the audit
found ...": the headset tour's `--from-sweep`). Exit code 1 when a play had a severity-3 finding.

## 5. Repeat plays (`-Plays N`)

One play proves little: Lazarus's squad takes either side from play to play and Miranda's face read 38 or 75 degrees by it
(research/110 section 12.3). `-Plays N` plays a scene N times in one launch, its save loaded again each time:
`tools/scene-reach.ps1 -Plays N` (each result line with `play`), `tools/sequel-conversation-audit.ps1 -Plays N` and
`tools/conversation-audit.ps1 -Plays N [-Holder <h>]` (the regression sets, the lock budget kept between plays), the sweep's
`-Plays N`. The judge: `conversation-stance.py --baseline-compare` compares each play (scene_audit.compare takes a list of plays per
scene and says "(in k of N plays)"), `--baseline-write` merges them (`scene_audit.merge_plays`: the findings' union with
`findingPlays`, each number at its worst play, every play's staging in `stagings`; a staging note only when a play's staging differs
from all of them). A write keeps the old entries of the scenes its window didn't play and names them (a set the lock's hour
stopped partway: ME3's seven scenes at two plays are about 70 minutes). Tests: tests/SceneAuditTests.py.

## 6. Commands

```powershell
tools\scene-sweep.ps1 -Plan                                   # samples and cost, no game
tools\scene-sweep.ps1                                         # the default sweep of the trilogy, in the background
tools\scene-sweep.ps1 -Games LE3 -Percent 10 -Hours 0 -Plays 2 -Eyes
tools\scene-sweep.ps1 -Report $env:LOCALAPPDATA\MEVR\scene-sweep\<sweep>
python -I tools\scene-sweep.py sample --game LE2 --percent 5 --hours 1 --out sample.json
tools\sequel-conversation-audit.ps1 -Holder <h> -Game LE2 -Plays 3 -WriteBaseline
```

Everything a sweep writes is game data (scene names, places): `%LOCALAPPDATA%\MEVR\scene-sweep`, never the repository.

## 7. First runs

### 7.1 The validation sweep (2026-12-03, `sweep-20261203-204141`)

`-Percent 1 -HoursPerGame 0.3 -Plays 2`, after the evening's three audit sets, in one chain with no one at the machine: 20:41 to
21:19 (38 min), each game's stretch opened, played and restored, exit 0, the report and `tour-candidates.json` written. The
machinery works unattended. What it measured is next to nothing:

| Game | Sampled | Plays | Started | Judged from above | Not started, by the runner's reach |
|---|---|---|---|---|---|
| ME1 | 2 of 257 | 4 | 2 (`sta60_stripperseat`) | 0: the seat stratum's scene is shown on the 3D screen by the mod's rules | `nor20_joker` (remote): the save's action began another conversation (`nor10_oculon_approach`) |
| ME2 | 2 of 318 | 4 | 0 | 0 | `twrli2_liara_end_h`: `open BioP_Exp1Lvl2` left the game off foot (a squad screen or a movie); `omggra_second_boss_c`: the approach stopped short |
| ME3 | 2 of 428 | 4 | 0 | 0 | `nor_chakwas_brandy`: `BioD_Nor_370Medical` not streamed by the arrival; `cat003_csec_escape_m`: `open BioP_Cat003` left the game off foot |

What it says:
- **Reach, not judging, is the sweep's limit on the sequels**: 0 of 4 sampled sequel scenes began. A sample drawn from every
  route-able scene spends its budget on routes that never reached a scene. Until the reach rate is known per arrival kind, sample
  from the scenes whose route has begun a scene before (scene-reach's `results.jsonl`, the tour planner's `--only-started`), and
  give new routes a budget of their own reported apart.
- **`open <map>` arrivals land on the map's opening screen** (a squad pick, a landing conversation, a movie) twice out of two:
  such an arrival needs the screen answered (as scene-reach's landing-conversation picks do) before the walk.
- **The seat stratum took a scene the mod shows on the 3D screen**: a seat sampled for first person should be one shown in the
  world. The report counted its plays as "judged from the records"; it now says "shown on the 3D screen by the mod's rules
  (nothing to judge from above)".
- A stopped approach with no distance printed "-1 units short"; it says "no distance measured" now (`scene-reach.ps1`).
- The new loads (section 8) were not exercised: none of the six sampled scenes used ME2's slot 991 or ME3's ride saves. Every
  sequel load of the sweep passed the strict way in 7-9 s.

## 8. Where a run's time goes (2026-12-03), and what was cut

Measured on the evening's chain (each set played twice, then the validation sweep), from the runner's timestamps and the load
receipts (`<session>\load-*\receipt.json`, `startedUtc` against the file's time):

| Set | Plays | Wall time | Of it |
|---|---|---|---|
| ME1 (`conversation-audit.ps1 -Plays 2`) | 22 | 26 min | about 70 s a play: 4 s setup, 11 s load, the scene (10-75 s, `-Pace full -Lines 4`), 5 s judging |
| ME2 (`sequel-conversation-audit.ps1 -Plays 2`) | 8 | 21 min | 2 loads of 180 s waited out (Miranda's fixture, slot 991) |
| ME3 (the same) | 14 | 56 min | 12 loads of 180 s waited out (`Save_0090`): 36 min of the 56; the scenes about 1 min each |

**The loads that waited out their timeout.** A load that passes takes 8-15 s. Over the week to 2026-12-03, 38 loads took the
whole 180 s (ME2 slot 991: 16, 48.6 min; ME3 `Save_0090`: 14, 42.2 min). Each had its identity transition (a new world and pawn
right after `mevr load`); none had the exact descriptor. Both saves write the game's own save as they load (the Lazarus
fixture at state 100 an autosave, ME3's docking ride a chapter save): `mevr savedesc` then names that one (the same career, no
name, index -1), never the save asked for, and `load.ps1` waited for a match that could not come. On ME3 the wait also kept its
wheel reply from ever being picked (`wheelPicks` empty in all 12), so the audit's own route answered the docking wheel, as it does
now on purpose.

The fix (opt-in, every other load as strict as before): `load.ps1 -AutosaveAtLoad` accepts that descriptor (the same career's
unnamed save, read after the transition; the receipt's `descriptorAccepted` says `exact` or `autosave at load`), and
`-ArriveAtWheel` takes the conversation standing two polls after the transition as the arrival without picking a reply (the
caller's route answers it). The sets and the arrivals carry them as `loadArgs`: ME3's six `Save_0090` entries and the four
`citadel-ride-*` arrivals `-AutosaveAtLoad -ArriveAtWheel` (the same state the timeout reached: the wheel unanswered), ME2's
Miranda entry and the `lazarus-100` arrival `-AutosaveAtLoad -WheelPick -1` (gameplay, as the timeout reached it). Offline:
`tools\le2-halcyon-run\test-load.ps1` (the descriptor cases). Expected: the ME3 set from 56 min to about 20, ME2's from 21 to 15.

**The live audit lost in the same run.** Every ME1 scene's report said "NOT MEASURED: no conversation was shown in the world": the
summary line held `walkInGuards` and `walkInGuardS`, which Windows PowerShell's `ConvertFrom-Json` refuses as one key, and the
runner swallowed the error. The count is `walkInGuardCount` now, ctest `mevr-json-key-case` lints every format string's keys, the
runner prints `UNREADABLE` instead (docs/knowledge/gotchas/powershell-json-keys-differing-in-case.md).

**What else would cut a run** (each a trade, for the owner): a second play only where the first found something or the baseline
records a split (most scenes agreed in both plays: about 40% of a set); a pace that lets each line play about 5 s and then skips
(the look judge needs about 3 s a turn; a drift later in a long line goes unseen); and, between landings, only the scenes a change
can move (the scene ledger's diff) and the canaries instead of every set.
