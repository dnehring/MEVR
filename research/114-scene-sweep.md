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

1. **Candidates** are the scenes a runner can start. ME2, ME3: the scene-reach routes (`%LOCALAPPDATA%/MEVR/scene-data/<game>/reach/routes.jsonl`, `scratch/` until 2026-12-11,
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
tools\scene-sweep.ps1 -Games LE3 -Percent 10 -Hours 0 -Plays 3 -AllPlays -Eyes
tools\scene-sweep.ps1 -Report $env:LOCALAPPDATA\MEVR\scene-sweep\<sweep>
python -I tools\scene-sweep.py sample --game LE2 --percent 5 --hours 1 --out sample.json
tools\sequel-conversation-audit.ps1 -Holder <h> -Game LE2 -Plays 3 -WriteBaseline
tools\scene-check.ps1 [-Plan]                                 # after a change: only what it calls for (section 9)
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
can move (the scene ledger's diff) and the canaries instead of every set. The owner said yes to all three (2026-12-03: "Please
proceed with your recommendations"): section 9.

## 9. The fast defaults (2026-12-03): adaptive plays, paced lines, checks by change, proven samples

Four changes, each the default now, each with a switch back.

**A second play only when the first calls for it.** `scene_audit.replay_reason(plays, base, have_baseline)` decides after each
play; `conversation-stance.py --replay-check <baseline|none> --since <the scene's first play> [--key <name>]` asks it (exit 3:
play again; 0: enough; it prints the reason). After one play, against a baseline (the regression sets): a regression
(`_compare_play`, the same as the comparison), a finding the baseline's own plays split on (`findingPlays` below `plays`), a scene
the baseline has no record of, or nothing judged in the window (the scene did not start). Without a baseline (the sweep): a finding
of severity 2 or more. After two plays or more: only plays that disagree. With a baseline only the scenes it can judge count (those
in it, a set entry's, `--key`'s), so a conversation that happens to play alongside doesn't call for a replay. Wired into
`conversation-audit.ps1` (the generated run script asks between plays), `sequel-conversation-audit.ps1`, `scene-reach.ps1`
(`none`: the sweep; the run lock's room checked and its deadline pushed before a replay) and the sweep (ME2/ME3 through
scene-reach; ME1 a level at a time: `scene-sweep.py replays --run <sweep> --map <level>` prints `only: a,b` for
`conversation-sweep.ps1 -Only`). `-Plays` defaults to 2 in the sets and the sweep (the most a scene plays); `-AllPlays` plays every
one (the variance study of section 5). The sweep's estimate counts a second play for `REPLAY_SHARE` (40%) of the scenes, and its
report says how many scenes were played again.

**Lines paced at 5 s.** A line that has played `-LineSeconds` (default 5 in the sets, scene-reach and the sweep; 0 in the
low-level runners, so other callers are unchanged) moves on by the game's own skip. ME1 (`conversation-from-save.ps1 -Pace full
-LineSeconds 5`): `mevr convo skip`, not while `mevr convo ahead` says someone walks now, never in a conversation's first 8 s;
its existing early end (nothing moves ahead: the stance written, the scene ended) stays. ME2/ME3
(`tools/le2-halcyon-run/line-pace.ps1`, used by `conversation-world.ps1` and `conversation-walk.ps1`): a new line is seen when
`mevr thespian cards`' "the current line's recording has X s left" jumps up; `mevr convo exit skip` after 5 s, never in the first
8 s, with the wheel up or with a second or less left; the run ends after 4 polls of "no conversation" once one was seen (a
`-Moment` never ends early). A set entry that needs its lines played out sets `lineSeconds: 0`. The pace is written into a baseline
(`pace`, `--pace` on `--baseline-write`) with the run's window (`since`), and a comparison against a baseline of another pace says
so in a note. The trade: a look that drifts off the player after 5 s into a long line, or an authored walk late in a line, is no
longer seen; the walks a scene has now are kept (ME1's `ahead`), the sequels' are not checked yet.

**Checks by what changed** (`tools/scene-select.py`, `tools/scene-check.ps1`). Each game's changes since its baseline was last
committed (`git log -1 -- <baseline>`; `-Since <commit>` for all; the working tree's changes and untracked code count), each path
classed by the first rule it matches:

| Changed | The game's check |
|---|---|
| `tools/scene_audit.py`, `tools/conversation-stance.py` (the judge) | the baseline's own run judged again, no game (`-Judge <since> -JudgeUntil <written>`); a baseline without `since` (written before this): the whole set |
| that game's runners (ME1: `conversation-audit`, `conversation-from-save`, the fake-headset session, recordings, replay, snapshot; ME2/ME3: `sequel-conversation-audit`, `steer-common`, the le2-halcyon-run scene scripts and loads) | a smoke: the set's first scene |
| that game's set, or the scene code it runs (`src/halcyon/le<n>/`, ME1's `game/ConversationWorld` and `*Le1.inc`, the sequels' `game/Sequel*`, and the shared scene, body and eye code: `core/vr/ConversationWorld`, `SceneAction`, `Floor`..., `game/Thespian`, `Body*`, `ArmIk`, `HeadTracking`..., `engine/BonePose`, `Skeleton`..., `plugin/ConversationWorld`, `CineScreen`...) | the whole set |
| other mod code, the build, the submodules | a smoke on every game |
| words (docs, research, notes, tests, `*.md`), other tools, the baselines, the installer, the loader, the voice DLL | nothing |

`scene-check.ps1` takes the run lock per game (`-Take -Wait`), runs the set's runner with the fast defaults, and puts the lock back;
`-Plan` prints the picks, `-Full` plays every set whole, `-WriteBaseline` plays every set whole and writes its baseline (commit
them after: the next check counts changes from there). A baseline plays every play (`-WriteBaseline` implies `-AllPlays` in both
audits): its `findingPlays` are what a later run's single play is trusted against. The rules are `scene-select.py`'s `RULES` and `SCENE_SHARED` (tests:
`tests/SceneSelectTests.py`, ctest `mevr-scene-select`). The trade: a change outside the scene code is smoked, not played whole;
`-Full` (and the regular sweep) is the backstop.

**The sweep samples proven scenes** (section 7.1: 0 of 4 sequel scenes began). `scene-sweep.py proven(game)`: started at least
once, the last attempt no failure, the last start shown in the world. ME2/ME3 read scene-reach's `results.jsonl` (`started` and
its `world`; the failures are `REACH_FAILED`); ME1 the conversation sweeps' results (`%LOCALAPPDATA%\MEVR\sweep\*\results.jsonl`
and the scene sweeps' `le1-p*`, oldest file first: `played` and the summary's `world`; anything else a failure). The pool on
2026-12-03: ME1 83 of 257 startable, ME2 9 of 316, ME3 6 of 426. The strata are drawn from it; `--explore N` (`-Explore`, default
1 a game) adds scenes not proven yet, reported apart ("Explored": out of the shares, a severity-3 finding there still sets the exit
code); one that starts in the world joins the pool, since `proven()` reads the same results. `-Unproven` samples every startable
scene, as before. The trade: a sample of proven scenes says nothing about the scenes no route reaches; the report says which pool
it drew from, and its "scenes that stands for" column still scales by the ledger's whole kind.

### 9.1 Measured (2026-12-03 23:01 to 2026-12-04 00:35, fake headset)

**The baselines rewritten** (`tools\scene-check.ps1 -WriteBaseline`, every scene played twice, one stretch a game; commit
`c6f52d63`):

| Game | Before (full pace, 2026-12-03) | Now (5 s pace) | Where the difference is |
|---|---|---|---|
| ME1 | 26 min | 25.9 min | none: the pace moved 0-2 lines a scene, the runner already ends a scene once nothing moves ahead; a play is its load (11 s) and setup |
| ME2 | 21 min | 13.4 min | about 6 min were the loads' wait on an autosave (fixed before this, section 8), the rest the pace |
| ME3 | 56 min | 21.2 min | the autosave wait (about 36 min before) and the pace on its longer scenes |

So the pace buys little on the sets: their scenes are short, and each play's fixed cost (load, setup, the stance tools) is most
of it. The lever there is the adaptive play (a routine run plays each scene once unless the first play calls for another).

**What the pace changed in the findings** (against the full-pace baselines, the same scenes): ME1's Council hearing gained a
`face-off-you` in both plays (a look starting 139 degrees off cut short 3.6 s in by the next line; staged: severity 1); ME2's
Miranda scene a `face-slow` in both plays (severity 1); ME3's refugee leader `too-close` in both plays (one of two before) and a
`hands-off-controllers` in one of two. Everything else read the same. The last is not the pace's: after that scene's dips the
drawn hands drift off the controllers (0.15-0.30 m at full pace, under the threshold; 0.26 m and 0.73 m in the two plays here),
ME3's arm IK after a cut; a rule no baseline excuses, so every check that plays the scene may show it until it is fixed.

**The judge path, used once** (2026-12-04 00:03): Opold's `face-off-you` in every ME1 play was the judge's: the live audit's
per-look list names the pawn's id (`BioPawn_2`), the records the person's name, so the hanar exemption (`face_axis_unknown`) and
the lying rule never matched a look (`scene_audit.same_person`, commit `aa52418e`). After that change `tools\scene-check.ps1`
picked "judge" on all three games and judged their baselines' runs again in 5 s with no game (ME1 and ME2 no regression, ME3
the hands above); `conversation-audit.ps1 -Judge <since> -JudgeUntil <until> -WriteBaseline -LineSeconds 5` rewrote ME1's
baseline from its run (a baseline written so records `until`, which `scene-select.py` reads as the run's end). Girard's and
Benezia's `face-off-you` stay: their lines' own gestures turn the head 86-89 degrees off while the game's look target stays on
the player (research/69, 2026-11-12: "authored").

**The sweep on the proven pool** (`tools\scene-sweep.ps1 -Games LE1,LE2`, 2026-12-04 00:05 to 00:35, run
`sweep-20261204-000516`; the report is local, `%LOCALAPPDATA%\MEVR\scene-sweep\<run>\report.md`): 30 minutes for both games,
ME1 17 (00:05-00:22) and ME2 13 (00:22-00:35), each stretch inside its 30 min cap, saves and the installed build put back.

| Game | Proven pool (startable) | Sampled + explored | Plays | Started | Played again | Findings (severity 2+) |
|---|---|---|---|---|---|---|
| ME1 | 83 (257) | 6 + 1 | 7 | 6 (`cha00_quarian_tali` and the explored `sta20_receptionist`: no conversation) | 1 of 5 judged (20%) | `cha00_trig_garrus_left_behind` `face-off-you` in play 1, clean in play 2 (flaky) |
| ME2 | 9 (316) | 2 + 1 | 5 | 5 (the explored `omghub_grizz_d` started in the world, clean) | 2 of 2 (100%) | `procer_vixen_intro_d` `in-a-line`, `speaker-hidden`, `authored-motion`; `procer_vixen_shuttle_d` `authored-motion`; every one in both plays |

What it says:

1. **The adaptive play did its job on ME1** (one scene in five played again, and that one's finding did not repeat: flaky, the
   case the second play is for). **On ME2 it cost about 4 minutes for nothing new**: both scenes' findings repeated exactly.
   A rule worth having later: no second play when every finding of the first is one the scene's baseline already holds in every
   play (stable by record); not built.
2. **A proven scene can still fail to start**: `cha00_quarian_tali` (proven by an earlier reach run) gave "no conversation";
   one in six. The pool is a better bet, not a promise; the report lists such plays under "Not started".
3. **ME2's proven pool is small** (9 of 316 startable scenes), so 5% is 2 scenes, and the kind table's "scenes that stands for"
   (210 framed, 130 stage) is not an estimate worth reading: two scenes from one level (Lazarus) stand for every kind they belong
   to. Widening ME2's pool (scene-reach on more ME2 levels, section 8) is what would make its sweep mean something.
4. **Lazarus's shuttle bay door stops the walk-in** every time (4 of 4 walks: "the approach is stuck", A once, then the rest of
   the way skipped); both Miranda scenes then start by their level's own event. `procer_vixen_intro_d` from there shows
   `in-a-line`, `speaker-hidden` and `squad-behind` (the player stands behind Jacob and Wilson, 163-166 degrees off at the
   opening, and Jacob between Miranda and the player at 50 s): the reach route's known findings (research/98 section 11.3: "the
   start decides"; the set's own start is clean past its baseline).
5. **New: `procer_vixen_shuttle_d` shows `authored-motion` in both plays** (Shepard seated; his chest moves 14.1 units against
   his head with the controllers still, at 41.7 s and 47.6 s, on a line), where research/98 section 11.3 had the scene clean 3 of
   3 on 2026-11-29. Not yet known whether the seat's work since (research/76 section 11) or the 5 s pace's cuts brought it; an
   A/B of the scene at the two commits (or at full pace) answers it. Open.

## 10. Coverage: how much of the game is first person (2026-12-04)

The owner's goal of 2026-12-04 ("as many first person experiences possible ... I would rather have an 85% good first person than
100% quality in flat"; then "total immersion") needs a number, so every change can say what it moved.

### 10.1 The measure (`tools/scene-coverage.py`, ctest `mevr-scene-coverage`)

Each conversation's outcome from the mod's own log lines (ME1's `convo:`, the sequels' `conversation world:`): **first person**
throughout, **flat, then first** (the after-load handover), **first, then flat** (an acted-on line), **flat** with its reason;
seconds split at the switch; the presence rules within 3 s of the begin count as flat; a world/screen loop counted once.
`harvest()` files every ended conversation once into `%LOCALAPPDATA%\MEVR\coverage\outcomes.jsonl` (keyed by the log's first line
and the serial), the script runs' session copies first; the game folder's log is skipped while a run holds the lock (it is that
run's: a script run's Khalisah was filed as the owner's play once before this rule). `report()` splits the owner's play from the
script runs:

    python -I tools/scene-coverage.py --games LE1,LE2,LE3 [--source play|runs|all] [--since <date>] [--top N] [--json]
    python -I tools/scene-coverage.py --log <LEnMEVR.log> --game LEn          one log, not filed

| Game | The owner's play | Script runs |
|---|---|---|
| ME1 | 37 of 37 first person (one until an acted-on line), 100% of 14 min | 35 of 36, 97% of 19 min |
| ME2 | 1 of 1 | 48 of 50 (2 after the load handover), 99% of 40 min |
| ME3 | 0 of 3 (the prologue's `proear_*` on 2026-12-02, "opened around a load", before `worldAfterLoad`) | 16 of 24, 61% of 15 min |

**By rule** (the census's verdicts, every scene the game plays in its conversation mode): ME1 296 of 309 first person; ME2 468 of
581 (109 the presence table, 4 acted on as a whole); ME3 599 of 757 (156 the presence table, 2 acted on as a whole).
`tools/sequel-scene-census.py` gained the `actedon` verdict for the table's whole-scene rows (`{n, "key", -1, -1}`: a line whose
node isn't known) and `actedOnLine` for the rest, which stay `world` (first person until the line).

### 10.2 What the first read found and fixed

**The after-load ping-pong** (ME2, 470 pairs in the headset tour's runs of 2026-12-03): the presence rules sent a handed-over
conversation back to the screen without clearing the load guard's flag, so the handover took it again every tick (the Illusive
Man's call after Veetor's door). Fixed: the presence rules' screen ends the handover (docs/systems/conversations-world.md "The
presence rules end the after-load handover").

### 10.3 The acted-on scenes in the game (`tools/scene-reach.ps1`, 2026-12-04 00:51-01:09)

- ME3 `citprs_khalisah2_d` (a whole-scene row): `someone acts on Shepard in one of its lines ...: on the 3D screen, the whole
  conversation`, as built.
- ME3 `citprs_batmil_balak_d` (the line toward entry 2): never reached its line; the presence rules sent it to the screen 0.35 s
  in, both its stunt actors hidden (`SFXStuntActor_3 hidden, SFXStuntActor_0 hidden`), the owner 1.8 m away in sight.
- ME2 `omghub_watchingthug_d`: started in the world, first person; the save's plot took another path before the touch.
  `omghub_shisk_d`: the approach stuck at a door. Next candidates with the touch on the first line: `twrmwa_addict_d`,
  `arvlvl1_kenson_d` (E0), `omggra_garrus_finale_d` (R0, R1), `endgm2_huddle_02a_d` (R1).

### 10.4 Two levers built behind keys (off until the owner's yes)

**`[Cinematics] worldNoPlace = presence`** (the sequels): the presence table's conversations held for the run-time rules instead
of the screen by rule, first person only when `cw::OverheardHere` agrees (a place for the player and one of the scene's people
shown within `worldAbsentM`, in sight). **`[Cinematics] worldWatch = 1`** (all three games): a cutscene from the player's view
with no track for Shepard watched in first person instead of the screen (`cw::WatchCutscene`). Their reach by the game files:
the presence table is ME2 109 and ME3 156 conversations; the no-track cutscenes (`tools/cutscene-census.py`, research/85's rules,
flavour and story, near shots) ME1 58 (14 min), ME2 166 (27 min), ME3 546 (148 min; upper bounds on the sequels, whose Shepard
binding the census undercounts). In every log on the machine no cutscene reached the no-track step yet (the sequels' 53
cutscenes "not from the player's own view" were all load transitions), so `worldWatch` is unit-tested, not seen.

**`worldNoPlace = presence` in the game** (ME3, citadel-ride arrivals, `mevr convo noplace presence` after launch: the preview's
ini is checked at launch, so a run can't add the key to it): `cithub_donnelly_recruit_d` (`SFXStuntActor_1 hidden`) and
`cithub_engineers_recruit_d` (`SFXStuntActor_2 hidden, SFXStuntActor_1 hidden`) went to the screen 0.35 s in, nobody shown;
`citprs_prop_director_end_a` never started (the approach blocked 1.3 m short). With Balak's soldier that is three ME3 Citadel
scenes in a row whose every person is hidden at the opening.

**Are those people shown later?** (a measure added for it, `game/SequelConversationWorld`: after a screen for hidden people the
scene's people are read again 3 s and 8 s in, `its people N s in, after a screen for hidden people: ... (still hidden | everyone
shown now: the screen was early)`). Rerun 01:31-01:39: Donnelly's and the engineers' stunt actors were **still hidden at 3.4 s and
8.4 s**, and the 3D screen's picture at their first wheel (`-EyeBurst`) framed a ceiling and an empty corner: nobody in shot.
So the presence rules read those scenes right. What the runs show is that the route fired these recruit conversations without
their people set up (the citadel-ride fixture's plot likely doesn't show them), so they are no test of `worldNoPlace = presence`.
Its first fair sight needs a presence-table scene whose people the level shows on the fixture's plot (ME2's `cithub_*_amb_a`
ambient conversations on the Citadel are the next candidates). Balak's soldier is the same open question (open issues 10b).

### 10.5 Where the coverage stands, and what is left

Conversations are first person almost everywhere the player engages one on foot: ME1 100% of the owner's play, ME2 99% and ME3
61% of the script runs' time (ME3's flat time is the docking ride loaded from a save straight onto its wheel, kept on the screen
by design: holding it once stopped the load after it; the presence rules; one acted-on scene). By rule the screens left are the
presence table (ME2 109, ME3 156: Shepard never placed, now `worldNoPlace = presence`), the acted-on lines (first person until
the line), ME1's 13 set pieces and remote shots (the owner's), and cutscenes with no track for Shepard (now `worldWatch`).
The owner's headset decides the two new keys; ME3's prologue (`proear_*`) is reached by the owner's own chapter save of
2026-12-03 (loaded only), below.

**`worldWatch` in the game, ME1** (2026-12-04 01:50-01:54, fake headset, `John02_93`: Feros's geth intro, a no-track flavour
cutscene by the census; `mevr convo watch off`, then `on`, one launch): the same both times, `moment: a walk of Shepard's, 10 s;
walked 0.0 m, carried 5.0 m, 1 dips` (`a dip from black ...: the script moved Shepard to another place`). The script teleports
Shepard as the cutscene starts, and the moment rule counts a teleport as his move, so ME1 already held it in first person and
`worldWatch` never came into it. The census's "no track" (no move track and no animation keys for the player's group) is not
the run-time rule's (no track moved him, no teleport, before 6 s or the scene's own camera), so the counts above are an upper
bound on ME1 too; the cutscenes `worldWatch` reaches are those where nothing at all moves Shepard.
The same A/B on Benezia's phase 2 (`John02_91`, Noveria, 02:21-02:25): `Benezia_Intro.SeqAct_Interp_0`'s move track walks Shepard
3.37 m, so it is a moment (held in first person, his pawn hidden, the view the player's) with the key off and on alike; 9.9 s in
its camera films a place 32 m from both and the remote-shot rule sends the rest to the 3D screen (the owner's rule of
2026-11-22). On ME1 the run-time moment rule (a track or a teleport of Shepard) already covers these cutscenes; `worldWatch`'s
reach is the cutscenes where nothing moves him (the sequels' provisional rule asks for a track only, so a teleport there still
ends as "no track": the sequels are where the key can matter).

**The partial acted-on path in the game, ME2** (2026-12-04 02:26-02:32, `tools/scene-reach.ps1 -Scene
twrhub_liara_first_intro_d`, the flow plan toward E3/E4: the acted-on line is the conversation's fourth with no reply before
it): `shown in the world, first person`; Liara's opening put Shepard 55 m away out of sight (a cut to his mark), he sat when the
scene sat him, and at 19.8 s `an acted-on line at 19.8 s (entry 4): the rest on the 3D screen under a dip; Shepard to the
stage's latest placement of him (1.00 m from the player's place)`. The chained `twrhub_main_contact_d` began in the world, first
person. The owner's choice of 2026-12-02 ("first person until that line") works on ME2 as built. It also showed a bug in the
measure: the mod logs the held part's end at that line as `conversation 1 ends (an acted-on line: ...)`, and
`tools/scene-coverage.py` took it for the conversation's end (first person throughout, 19.8 s); fixed (an acted-on "ends" is the
switch; the test has Liara's lines), the run's rows filed again: ME2's script runs 47 first person throughout, 1 first then flat.

**`worldNoPlace = presence` on ME2** (2026-12-04 02:58-03:08, `open-late` arrivals, `mevr convo noplace presence`): Serrice's
ambient conversation (`twrhub_serrice_amb_a`) and Tali and Garrus on the Citadel (`cithub_taligarrus_h`) never began (the trigger
walked into and the level's start fired: nothing in 10 s; their plot doesn't hold on that save). Omega's gang log
(`omgpra_gang_log_a`, fired from `Quarantined_Turians`) began and went to the screen 0.36 s in: `nobody of it near and in sight
... its people: none but Shepard; the nearest shown none`. It is a recording: voices with nobody to see anywhere, which the rule
had sent to the screen for want of a person near. **Changed**: `cw::OverheardHere` holds for a conversation with no people but
Shepard at all (voices only: a log, EDI over the ship's speakers, an announcer), unless his pawn is hidden; unit-tested.

**`worldAfterLoad = 2`** (the default since this date): the owner's ME3 play of 2026-12-03 left the Earth opening
(`proear_walk2trial_m`, `proear_elevator_v`, `proear_trial_m`, 134 s together) on the screen as `opened around a load`: a new
game has no world on foot before it, so the rule of 2026-12-03 (the same world only) never handed it over. The rule now hands
over in another world too once it is read, nothing streams and it has been drawn 3 s (`cw::AfterLoadLimits::otherWorlds`,
unit-tested); `worldAfterLoad = 1` is the old rule.

**The voice-only change in the game** (ME2, 03:11-03:21, same arrival): `omgpra_gang_log_a` now `overheard where the player stands
... a place for the player (its people: none but Shepard)`: an opening stay, the view the player's, the stick walking him.
`nor_ai_edi_remind_h` has no route (its start names no originator, owner or stage). The same stretch replayed Liara's first meeting
(the route's fallback fired `Talk_to_Liara`): first person to its acted-on line at 19.8 s, as before; `twrhub_main_contact_d`
after it in the world, seated by the seat rule.

**`worldWatch` on ME2, not yet a fair test**: the census's no-track candidates near a reachable arrival are few (Kasumi's bar
interps play a gesture on the player: a scene action, not a watch; Illium's taxi `ANIMCUTSCENE_TwrHub_MassTransit`, a car landing
4.9 m away). Shepard put beside the cab terminal (`mevr setloc`) and the cutscene's sequence fired directly
(`mevr instances Engine.Sequence ANIMCUTSCENE_TwrHub_MassTransit`, `mevr activate 0 0`): the matinee ran 9 s and its black screen
followed, but the game stayed in game mode 0 (explore camera) throughout, so no moment began and the key never came into it;
the eye's picture 4 s in framed the car close (the matinee's director moving the game's camera on foot). Fired from inside, the
cutscene skipped what the terminal's own chain does before it (the cinematic mode, the taxi's GUI), so this says nothing about
the cab as played. A fair test needs the player's own use of a no-track cutscene's start (`-Scene`-style routes for cutscenes),
which tools/scene-reach.ps1 does not have.

**ME3's opening on Earth in the game** (2026-12-04 03:31-03:41, ME3 renderer preview, the owner's career of 2026-12-03, its
`ChapterSave` loaded only with `-AutosaveAtLoad -ArriveAtWheel`; `mevr convo world on` after launch, as the preview's ini has
the world mode off): the walk to the hearing, the elevator and the hearing each opened `around a load` and were handed over by
`worldAfterLoad = 2` (`a world new since the last stretch on foot`): 2.0 s, 2.0 s and 16.6 s in (the hearing waited for
`BioD_ProEar_000` and `BioD_ProEar_140Invasion` to stream, then 3 s drawn). Each: a place for the player by the presence rules,
the opening a Cut to his mark, the head drove the body (10.8 s, 52.5 s, 58.3 s). Against the owner's play the day before, 134 s
of the prologue move from the screen to first person. What the run shows is left: the elevator (`BioD_ProEar_125Elevator`)
carries Shepard 41 m and 51 m down while the view stays, two dips catch up (`the scene's place for Shepard rests 41.28 m from the
player ... another space: the player goes there under a dip`), his body hidden 18.5 s of 65 s; the eye snapshots (taken every
36 s at the fake headset's fixed yaw) show the corridor and the hall drawn, the speakers out of that fixed view.

**A hole in the load guard, found checking `worldAfterLoad = 2` against the docking ride** (ME3, 03:42-03:55, Save_0090 loaded
twice in one launch, reply 0 then 1, `load.ps1 -AutosaveAtLoad -WheelPick n`): the first load (from the start menu) kept the ride
on the screen (the world never drawn 3 s in its 13.7 s) and the Citadel loaded. The second, loaded from gameplay in the Citadel,
opened the ride 1.4 s after the player last stood on foot, in the old world: the guard (3 s on foot, the last tick on foot under
2 s ago) took it for a conversation begun on foot, `shown in the world, first person`, a moment held the view over its movie,
and the load after it stuck (game-watch: no world drawn in 250 s). That was the rule before today's change too. Fixed: the stretch
on foot counts only in the world the conversation or cutscene opens in (`footHere`, WorldInfo and its index), in the guard and
the moment's "from the player's view". Rerun (03:53-03:54): both rides `the game opened it around a load`, the second logged `a
conversation opens in another world than the stretch on foot 1.3 s ago`, both loads finished. (A first rerun collided with
another session's launcher test, `MassEffectLauncher` from a temporary `mevr-updates` folder: launch.ps1 never adopted the real
game, and finish.ps1 refused to stop it; quit by the console and finished by hand.)

### 10.6 ME3's elevator: a walk the rest rule never judged (2026-12-04)

**What the scene does** (`proear_elevator_v`, `BioD_ProEar_125Elevator`; the first run, 03:36-03:38, its scene trail and log):
there is no ride. The hall is a set: Kaidan, James and Anderson stand at z 15522 throughout, the walkers at 15520-15926, and
neither `FastTrace` nor the actor trace (`Actor.Trace`, `bTraceActors`) meets a floor anywhere in it. Shepard is walked through
it by his move track (1,625 placements withheld at the source, each the next point of the walk, the last beside Anderson at
(-63592, 20377, 15522)), and the stage once puts him 51 m straight down (-63811, 24225, ~10500): over no floor, 39 m from anyone,
where the scene parks him out of its camera.

**Why the player stayed 64 m from the group.** `StepScenePlace` judged the scene's place for Shepard after "a second without an
ask". A track asks every tick, even when it holds him still, so while a track played nothing was judged: only the stage's two
single placements were, and the second of them was the parking place. Three faults, three changes:

1. At rest now means the wanted place has stayed within 25 units for a second (`cw::StepWantRest`, fed by every ask from the
   stage and the track). A walk moves the place on and starts the count again.
2. A place over no floor with none of the scene's people within 10 m (and 3 m up or down) is parked: the player stays
   (`OpeningFacts::peopleNearMark`, `cw::DecideOpening`). Unknown people (-1) keep the old rule.
3. "Decided already" compares in three dimensions: a shaft's foot lies straight under its top.

**Runs** (the owner's chapter save of 2026-12-03, `proear-le3.ps1`, ME3 renderer preview):

| Run | Build | Dips | Where the player ends | Body hidden |
|---|---|---|---|---|
| 03:36 | before | 2 (41 m; 51 m down) | 64 m from the group, 51 m below it | 18.5 s of 65 s |
| 04:06 | 1-3 | 0 | 39 m away: every place read "no floor, 0 people" | 18.0 s |
| 04:18 | 1-3, people counted by the player's controller (the count had been handed the conversation object and found nobody), the actor trace for the floor | 8 | 0 m from the scene's last place | 13.4 s of 66 s |
| 05:33 | the people as floor, stunt actors not a wall (5dc8884a) | 1 (a door between) | walk-ins shown up to the scene's last place | see below |

The 04:18 run's 8 dips were short steps (1.6 m to 6.7 m and one of 32.5 m, in sight, the same height) that could not be walk-ins
because no floor was found, and one with Anderson between (a stunt actor read as a wall). The last change: the scene's people
standing there at that height count as a floor for a walk-in, and a stunt actor between the eyes and the place doesn't break
the sight line (people are walked round). Unit-tested; not yet run: the game would not launch twice after it (04:30 and 04:35;
no launcher process at all after Steam's request), and the EA app could not be restarted from here.

**Predicted from the 04:18 run's log** (each logged place run through the new `cw::DecideOpening`): 6.20, 6.69, 32.53, 1.59,
6.00, 2.27 and 3.24 m (in sight, the same height, 3 to 9 of the scene's people there) become walk-ins; 1.60 m with Anderson
between becomes one if `InSight` alone passes (the log kept only the combined verdict); 42.20 m 8.46 m up with nobody there
stays parked; 0.36 m stays. So 0 to 1 dips instead of 8. On the fake headset nobody walks, so the later places are measured
from where the player still stands and may differ from these.  

**The 05:33 run of this build** (stretch `%LOCALAPPDATA%\MEVR\sessions\20261204-053243-916-LE3-proear`; three tries before it
never launched: the EA app's cloud sync stuck from a launch while it was offline, gotchas/ea-cloud-sync-stuck-after-offline-launch):

| Conversation | Length | Places judged at rest | Walk-ins | Dips |
|---|---|---|---|---|
| `proear_walk2trial_m` | 14.2 s | none (the stage only) | 0 | 0 |
| `proear_elevator_v` (the hall) | 67.9 s | 8 | 7 (6.2, 32.5, 34.1, 32.5, 31.4, 33.2, 30.5 m; "no floor there", 4 to 10 of the scene's people within 10 m) | 1 (11.3 m with `SFXDoor_2` between: another space, as it should be) |
| `proear_trial_m` (the walk to the hearing) | 74.9 s | 3 | 3 (4.1, 8.3, 6.1 m, a real floor) | 0, then the rest on the 3D screen at an acted-on line |

So the hall's 8 short-step dips are gone: people standing at the mark's height stood in for the set's missing floor, and two
places with a stunt actor between (`SFXStuntActor_17`, `_14`) were walk-ins. The 30-34 m distances are the fake headset's: the
player never walks, so every later place is measured from where he still stands; walking after the markers, each would be a few
metres. Each conversation still opens with a cut ("where he stood isn't known": a loaded save, `worldAfterLoad`), and Shepard's
body is hidden while his drawn head is 0.7 to 4.3 m from the eyes, which is the test's lack of controllers (see "What carries
the head" below).

**A player who follows the markers** (06:15 run, stretch `*-LE3-follow`; a new test verb, `mevr convo walk mark [s]`: the test
stick aimed each tick at the scene's current place, `gC.scenePlace`, sent every 6 s by `follow-le3.ps1`, the wheels answered
as before):

| Conversation | Walked | Dips | Places judged at rest |
|---|---|---|---|
| `proear_elevator_v` | 47.2 m | 0 | 6.2, 8.0, 34.3, 22.3, 12.8 m walk-ins, then 1.4 and 0.9 m "where he stands" (caught up), 3.1 m |
| `proear_trial_m` | 7.1 m | 0 | 4.1, 7.7, 5.8, 2.1 m walk-ins |

The door's dip of the standing run is gone (a player who keeps up never has a door between him and the next place), the
walk audit found no wall, ledge, trigger or drop on the 47 m (`walkThroughWall 0`, `walkOffLedge 0`), and the hall ended in
its authored formation round Anderson ("an audience facing SFXStuntActor_1 ... nobody moved"). What is still off: Shepard's
drawn head is more than 0.3 m from the player's eyes for 42.7 s of 66.7 (the elevator) and 44.4 s of 74.9 (the trial walk;
`gapOverS`), so his body is hidden for the player most of the walk (the head drive's fallback). The view itself stays on the
body the mod keeps (`eyeOffS 0.0`); the drawn head is elsewhere. Not his move track: `OnMoveTrack` withholds every
one of his asks while the scene is placed (his 1,659; the hook's 63,221 calls are every actor's). Unknown what carries the
head (an animation's root motion, the pin's lag behind a walk, the head bone's pose) **[verify]**: the scene trail records the
scene's people, not Shepard, so the next step is his head bone, pawn and pin in the trail per tick, then withhold what moves it.

**What carries the head** (06:27 run, a trace added to `StepHeadDriveTick`: every 2 s while the head drive hides him, `hidden
body: pawn (..), pin (..), head (..), eyes (..); head from pawn, pawn from pin, eyes from pin`): the pawn sits on the pin (0.00 to
0.07 m) and the eyes 0.34 m from it, while the drawn head bone is 0.6 to 5.4 m from the pawn (at the elevator's end the pawn
held still and the head went 1.21, 3.52, 5.39 m away). So it is the scene's animation carrying the mesh's bones (root motion
on the mesh), not the pawn or the track. And it is the test's, not the player's: `arm IK writeback: idle` for all 95 of the
run's status lines. The fake headset has no controllers unless a recording is replayed, so arm IK and the body follower,
which slide the whole body under the view in a held scene (`BodyAway().on`: no slide limit), never ran. The run below replays
tracked hands (`make-walk-recording.py --plan stand:600 --hands chest`, `replay.ps1 -Loop -Inputs`).

**With tracked hands** (06:38 run, stretch `*-LE3-follow-hands`, the same follow script with the replay; the mod as the 06:27 run's):

| Conversation | Walked | Cuts | Head drive | Hidden | `gapOverS` (was) |
|---|---|---|---|---|---|
| `proear_walk2trial_m` | 0 m | 0 | 17.4 s | 0 | 0.1 s |
| `proear_elevator_v` | 47.1 m | 0 | 63.8 s | 0 | 0.1 s (42.7 s) |
| `proear_trial_m` | 7.1 m | 0 | 58.3 s | 0 | 0.0 s (44.4 s) |

The body follower kept his drawn head at the eyes through both walks (the log's mode: `the player's head drives the whole body,
away from the pawn`); the largest gaps (`at most 12.31 m`, `8.60 m`) are single ticks at the stage's jumps, a tenth of a second in
all. So the hidden body was the test's, and a sequel run judging Shepard's body needs a replayed recording with hands, as the
LE1 runner's notes already say. The trace stays: it names what moved apart whenever the fallback hides him again.

**The chain after a load: conversation, cutscene, conversation** (07:01 to 07:19 runs, the same script). The cutscenes between
ME3's opening conversations all went to the 3D screen, and every conversation after them was guarded as "around a load" (2 s
on the screen, then a Cut). Three causes, each fixed in `game/SequelConversationWorld` and checked by a rerun:

1. **The moment rule's decline outlived the conversation after it.** `gM.declined` (one decision per cutscene) is cleared only
   when `TickMoment` sees a mode that is not cinematic, and `TickMoment` never runs in the conversation mode. The intro crawl's
   decline (06:40) kept the walk to the elevator (after `proear_walk2trial_m`) off the moment rule, with no log line. Fixed: a
   conversation's start clears it (`a conversation began: the next cutscene is judged afresh`).
2. **A held scene's place had no world.** `End` handed the conversation's place on as the place on foot (`gFoot`,
   `gFootPov`) but not `gFootWorld`, and the moment rule takes a place only in the same world. After a load the player was never
   on foot there, so every cutscene was "not from the player's own view". Fixed: `NoteFootWorld()` from `End` and `EndMoment`.
   Then the walk to the elevator was `held in first person (the script's Shepard walks, the view is the player's)` (moment 2),
   and so was the elevator's exit (moment 4: under the game's black the view went with him 107 m, facing his way).
3. **The load guard took only a stretch on foot.** `gFootSettledAtStart` needed 3 s on foot, which a chain of held scenes never
   has. Fixed: straight after a scene held in this world (`gEndedShownMs` and the place under 1.5 s old, the same world) the
   conversation is from the player's own view, as the moment rule already said. `proear_trial_m` (after moment 4) then began
   `shown in the world, first person`, opening stay, `afterLoad: false` (was: the screen 2 s, then a Cut).

Moment 2's cutscene parks Shepard's pawn at the world's origin (753 m in a tick). On ME3 no other actor stands in for him: his
own mesh is drawn where the cutscene's animation puts it (research/85 "Why the root positions": an imported cutscene carries each
actor's place in its root bone). By the parked pawn the walk's circle was 700 m off (the stick could not walk), no marker was
drawn (`no walk's end`), and once the scene walked on, the camera was 30 m from the player standing behind: a remote shot to the
screen after 13.4 s, so `proear_elevator_v` opened from the screen with a Cut.

4. **The parked cutscene's place** (07:24 run): `ScenePlaceOfShepard` takes his animated head (`ShepardSceneHead`: arm IK's,
   before the body follower slides the body to the player) as his place while the pawn is parked, at a pawn's height (the head
   0.76 m over it). The walk's circle, the remote-shot distance and a WalkEnd floor marker that follows him go by it; `mevr
   convo walk mark` follows a moment's marker too. Moment 2 was then held for all its 51.5 s: `his pawn parked at the world's
   origin, Shepard drawn where the cutscene's animation puts him ... 0.33 m from the player`, 9 floor markers, the scripted
   player walked 53.2 m after them (audited: 0 walls, ledges, triggers or drops), no remote shot, and `proear_elevator_v`
   began `shown in the world, first person` with a walk-in (its one dip later is the door rule, `SFXDoor_2` between). ME2's
   stand-ins are mostly a separate `PC_` actor (his parked head stays at the origin, the helper gives nothing), but Freedom's
   Progress's Tali reintroduction (`ANIMCUTSCENE_ProFre_200_TaliReIntro`) parks the pawn and draws it: the scene-check run of
   2026-12-04 08:03 followed him there (`Shepard drawn ... (-9396, 15625, -12082), 4.27 m from the player`, 5 floor markers).
5. **A conversation straight after a moment** (07:35 and 07:46 runs): handing the player's own place to the conversation's
   opening (no dip to Shepard first) left him on the floor below when Shepard ended on the elevator's lift (6 m up: the lift
   carries only one standing on it; two dips caught him up). Kept only at the player's height, on a floor that did not carry
   Shepard during the moment (`RideBase`'s distance, not whether he has a base: the first gate, "the world's own floor", took
   the Tali reintroduction's static `BlockingVolume_2` for a lift and dipped 4.06 m) and not under the game's black; at the
   elevator Shepard's place was 6 m up, so the moment joins him under a dip as before (2.54 m).
6. **The scene set after these changes** (ME2, `tools/scene-check.ps1 -Games LE2,LE3`, 2026-12-04 07:57): three flags, none
   from them. `procer_vixen_intro_d` (Miranda, no moment before it) opened alike in both runs; only where the game had walked
   Wilson by then differed (put back 4.3 and 4.1 m in the baseline's plays, 3.9 and 3.2 m in today's), which swaps Wilson's
   and Jacob's circle places (score 2.7/2.6 against 2.3/2.2). The swapped staging gives the pose jumps (Wilson's head 9 cm in
   a tick during his walk-in) and two more looks that miss the player: the circle's near tie is fragile, the code it runs is
   the baseline's. `profre_tali_intro_d#reintroduction`'s one look at his body came in one of two plays, both opened `stay`
   after the moment's dip as in the baseline.
7. **Tali's reintroduction without the dip** (08:37 run, after item 5's gate went to `RideBase`'s distance): `moment 1: a
   conversation began after 13.3 s: the view stays where the player stands, 2.97 m from Shepard`, then `opening walk in` (no
   black). The set's entry now follows the markers as a player would (`during: mevr convo walk mark 25`: 1.1 m in the moment,
   1.5 m in the walk-in); standing still 4 m off, the looks were judged from the wrong place (3 of 5 missed). Walked: gone are
   the baseline's speaker-behind and squad-behind; new are the walk-in's authored-motion (Shepard's idle chest 4.8 cm while the
   player stands short of the mark, as in Miranda's walk-in baseline), Miranda's one face 113 deg off at 5.9 s and a face 0.2 s
   over its turn. Accepted as the entry's baseline (both Tali entries written from this run; the others kept).

The whole opening after the load is now first person: conversation (a Cut, nothing before it in the world), the walk to the
elevator (held, followed), the elevator's conversation (a walk-in, one door dip), its exit under the game's black (held), the
walk to the hearing (stay), and the hearing until its acted-on line (the screen, by the owner's rule).

**Left:** in the headset, whether walking after the markers through this hall reads as walking with Anderson (the owner's).
The hidden body through the scene's walk was the controller-less test's (above).

## 11. The ME2 and ME3 sweep of 2026-12-04 evening: why scenes did not start, and a rerun from a clean build

**The first sweep** (`sweep-20261204-185424`: `tools\scene-sweep.ps1 -Games LE2, LE3 -Percent 4 -Hours 1.5 -Plays 1 -Unproven
-ApproachM 6 -Seed 20261204`, from `build-sweep`, a snapshot of the shared `build-trilogy`): ME2 started 5 of 15 (4 judged), ME3
played 0 of 9 (11 more cut by the run lock's cap). By outcome: ME2 not-streamed 6, load-failed 3, not-started 1; ME3 load-failed
6, approach-blocked 2, not-streamed 1.

**Attribution first** (the owner, the same evening: other sessions develop in the shared checkout, so a failure may be theirs):
the snapshot carried the performance session's uncommitted host changes (`src/halcyon/le1`, `src/plugin`), but every failure was
a scene's first attempt, and the scenes proven before still started in the same run. So the failures were the runner's reach, not
a regression in the mod. Two causes were fixed in `tools/scene-reach.ps1` (`ac6c39eb`):

- **A landing wheel that came back** (twrasa_pinnacle, arvlvl2_arrivaltimer): the arrival picked card 0 each time and looped. It
  now reads the wheel's cards (`[i] reply n category n style n: text`), keys the wheel by its card texts, and picks the first card
  it has not tried on that wheel (the last when all were).
- **The scene's level not streamed** (7 scenes): `Stream-In` finds the level's streaming volume in `mevr stream list` (a plain
  state whose visible list holds the package, `mevr stream touch`; else a named state, `mevr stream state <name> on`) and waits up
  to 40 s for its chunk to draw, then re-reads the route. A result says `streamed: true` when it did.

Left as they were: ME3's "not on foot after `open`" (the squad screen, a landing conversation or a movie held the game: 6), the
approach that stops short of a waypoint (approach-blocked), and one "the world was not drawn after loading Save_0031" (perhaps
the machine's; not seen again).

**The rerun** (`sweep-20261204-202548`, the same flags and seed with `-Retry`, from a clean worktree build of `build-trilogy` at
`ac6c39eb`, so no other session's uncommitted change was in it): stopped after 11 ME2 scenes in 29 minutes (the session was
stopped; `tools\le2-halcyon-run\finish.ps1 -Holder sweep-reach-rerun` restored the machine, 0 differences). ME3 never began.

| outcome | scenes | which, and why |
|---|---|---|
| started | 5 | by A: omghub_marsh_d, cithub_avina_lower_d (two plays a player could have begun: research/117 section 6); the event fired: cithub_first_time_d, omghub_grizz_d, omghub_gra_driver_a |
| not-started | 4 | "no start began it (the level state, the owner absent, a gate)": twrli1_liara_endmission_d, omgpra_body1_t; **"runner: Access is denied"**: citasl_stalk_intro_c, omgpra_batarian_merc_d, both right after the scene's setup (`mevr convo stances on`), cause not found yet |
| not-streamed | 1 | arvend_hackett_d: BioD_Nor_Hackett, no streaming volume names it (`Stream-In` found none) |
| approach-blocked | 1 | norcr1_post_debrief_h: the walk stopped 13.9 m short of a waypoint |

What it shows and what it does not:

- The sample was not the first sweep's: `-Unproven` leaves out the scenes proven since, so the same seed drew other scenes (only
  omghub_grizz_d is in both). Per scene the fixes are unproven: no wheel looped and no load failed in 11 scenes (3 of 15 before),
  but `Stream-In` never fired (`streamed` false in every result), so the drop in not-streamed (1 against 6) is the sample's.
- New runner faults: the two "Access is denied" (a file the runner writes or moves while it is busy, or a permission; the next
  step is the line that throws, which the runner's catch does not print), and one load refused with "Save or runtime artifact
  changed during load" (`load.ps1`'s receipt keeps one hash per watched file, so which of the exe, the ASI, `LE2MEVR.ini`,
  `.modpath` and the mod DLL changed is not recorded; the scene went on by opening its map).

**Next for the runner**: print the failing line in its catch (the "Access is denied" pair); record both hashes in a refused
load's receipt; begin scenes as a player does (walk to the ledger's engage place, face the owner, press A; fire the event only
when that fails), which research/117 section 6 needs for truth; then rerun with an explicit list of the first sweep's failed
scenes rather than `-Unproven`, so the fixes are measured on the scenes they were made for.
