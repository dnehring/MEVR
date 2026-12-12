<!-- SPDX-License-Identifier: MIT -->
# 113. The headset tour: the owner judges first-person scenes in the headset, one click a scene

Status: built (lane tour, 2026-12-03); checked offline (section 7) and in the game on the fake headset, ME1 and ME2
(section 8, 2026-12-03: two driver bugs fixed there); the first real run is the owner's
(notes/headset-checklist.md section 1, "The headset tour's first real run").

## 1. Why

The first-person scenes (docs/systems/conversations-world.md) are judged by the audit from above and by the image oracle, but
the last word is the owner's, in the headset. Until now that meant a save per scene, found by hand, and a verdict typed after
the session. The tour makes it one sitting: 10 to 15 scenes of ME1, ME2 and ME3 in about 20 minutes. A PC-side script loads
each stop's save and starts its scene; our menu shows the stop and takes the verdict in one click; every verdict is recorded
against its scene and summed up at the end.

## 2. The pieces

| Piece | File | What it does |
|---|---|---|
| The stop list | `tools/headset-tour.py plan` | picks the scenes and writes a tour (JSON, identifiers only) |
| The driver | `tools/headset-tour.ps1` | per game: backs up, launches, then per stop loads, starts, waits for the answer, records |
| The menu | `assets/menu/main.rml` (Tour section), `src/plugin/HeadsetTour`, `src/core/vr/HeadsetTour` | shows the stop, writes the answer |
| The summary | `tools/headset-tour.py summary <run folder>` | `verdicts.md` per stop and per kind, the checklist lines it proposes |
| Runner switches | `tools/le2-halcyon-run/{prep,launch,load,restore,finish}.ps1 -RealHeadset`, `tools/fake-headset-session.ps1 -RealHeadset`, `tools/conversation-from-save.ps1 -StartOnly` | the existing runners, on the owner's headset and installed build |
| Example | `tools/headset-tour-example.json` | a 12-stop tour (4 a game), as `plan --only-started --max 12` wrote it |

Files on the machine (never committed): `%LOCALAPPDATA%\MEVR\tour\stop.json` (the stop shown), `tour\answer.json` (the
answer), `tour\tour-<time>.json` (plans), `tour\<yyyyMMdd-HHmmss>\` (a run: `tour.json`, `verdicts.jsonl`, `driver.log`,
`verdicts.md`).

## 3. Running a tour (the commands)

1. The owner has a build with the Tour section installed: `tools\play-latest.ps1` once this lane is on main.
   `tools\mevr-status.ps1 -Has <commit>` says YES per game.
2. Plan: `python -I tools\headset-tour.py plan --games LE1,LE2,LE3 --only-started` (default `--max 15`, `--per-kind 1`).
   It prints the stops and the file it wrote (`%LOCALAPPDATA%\MEVR\tour\tour-<time>.json`). Other sources:
   `--keys LE2:procer_vixen_intro_d,LE1:jug20_wrex` (a hand list, in that order), `--from-sweep <scene-sweep run folder>`
   (its `tour-candidates.json`: `[{game, key, kind, why}]`, the `why` shown with the question).
3. Look at it without the game: `tools\headset-tour.ps1 -Tour <file> -Plan` (each stop's save, route, place, starts).
4. Nothing else runs (`tools\mevr-status.ps1`: no game, the run lock free). The owner puts the headset on (SteamVR or
   Link running, as he plays).
5. `tools\headset-tour.ps1 -Tour <file>` (in the background for an agent: it runs as long as the owner takes). `-Games LE2`
   for one game, `-From 6` to resume at stop 6, `-WaitLock` to wait for the run lock.
6. The owner plays each stop and answers in the menu (both sticks open it, on Tour). The script prints a line a minute while
   it waits; it has no cap on an answer, but the run lock's cap is 15 minutes after the last answer (each answer extends it,
   never past the hour from the take).
7. At the end it prints the summary and the proposed checklist lines: `tour\<time>\verdicts.md`. A Problem's report is in
   `reports\inbox\<stamp>-<game>` (its description starts `[tour:<id>]`), `tools\mevr-reports.ps1` lists it.

## 4. The stop list (`headset-tour.py plan`)

Each stop is `{id, game, key, kind, holds, source, title, check, how, lastOutcome, reach}`:
- `id`: `<game>:<key>` (unique in a tour; an audit-set variant adds `#<variant>`; a moment's long key is shortened to its
  sequence and object, `Drinking.SeqAct_Interp_0`).
- `kind`: framed, stage, moment, walk or screen; `holds`: seat, ride, black (scene-reach's hold classes).
- `check`: the question, by kind (`KIND_CHECK`) and hold (`HOLD_CHECK`), after the context: the sweep's `why`, or the audit
  set's description of the scene. A scene last played on the 3D screen (`world: false`) asks the screen's question.
- `how`: the menu's "To start it by hand" line (`use`: face it and press A; `touch`: a step into the trigger; else none).
- `reach`, ME2/ME3: `save` (`<career>\Save_NNNN.pcsav` under the game's save root) or `fixture` (`{from, state?, career,
  slot}`: written into the runner slot 990-999, `lazarus-fixture.py --state` when it has a state), `route` (console lines
  after the load; `open` and `mevr convo pick` wait for the drawn world), `before` (console lines; `sleep:N`, `face:<yaw>`,
  `faceat:X,Y`; a `walk:` line is skipped: no stick without the owner), `face` (world yaw in degrees), `starts` (tried in
  turn: `a`, `fire:<class>:<object>@<input>`, `wait`), `expect` (the conversation the begin line should name).
- `reach`, ME1: `{career: John02, slot, list: tools/conversation-headset-sample.json, firstSlot: 80}`: the numbered save
  `John02_<slot>` that `tools/conversation-sweep.py saves` wrote, played by `conversation-from-save.ps1 -All -Only <slot>`.

Sources and choice:
- ME2/ME3: `scratch/scene-reach/<game>/routes.jsonl` until 2026-12-11, since then the scene tools' durable home
  `%LOCALAPPDATA%/MEVR/scene-data/<game>/reach/routes.jsonl` (tools/scene_data.py; `--reach-dir` names another) with the last line per key of `results.jsonl`. Scored: started in the world 0, started on the screen 1, never
  played 2, anything else 3; `--only-started` keeps 0 and 1. One route per kind, then one per hold class not yet covered
  (`--per-kind N` for more), then from `tools/conversation-audit-set-<game>.json` one stop for each kind the routes didn't
  give (an audit stop's start is the set's `start`, its place the set's `before` and `faceYaw`).
  A route becomes a stop only with an arrival, a stand point and at least one start: `before` = `mevr instances
  SFXGame.SFXPawn_Player TheWorld`, `mevr setloc 0 X Y Z+40` (the stand point), `sleep:2`; `face` = the angle from the stand
  point to the use point (else the route's `face`); `starts` = the route's fires, with `a` first when the last result was
  started by A or the method is `use` with no fire.
- ME1: the ten scenes of `tools/conversation-headset-sample.json`, slots 80-89 in its order.
- `--max N` (default 15) keeps N, taken from each game in turn; within a game one of each kind first, then one of each
  (kind, holds) class, then the rest.

## 5. The driver (`headset-tour.ps1`)

Order: the games LE1, LE2, LE3, each game's stops in one launch (stops are sorted by game first, the plan's order within).

ME1 segment:
1. The run lock taken as `-Holder` (default `headset-tour`) with a restore line for the watchdog (the newest
   `<date>_<time>-tour` session's put-back, then the release).
2. `fake-headset-session.ps1 -RealHeadset -Tag tour -Command "& '<this script>' -Inner LE1 ..."`: it refuses unless
   `[Debug]` or `[Debug.LE1] requests = 1` is in settings.ini, backs up the ME1 saves, launches through Steam (no deploy, no
   fake headset, the owner's inis and settings untouched), waits for a player in the world and runs this script again, in the
   same process (the tour's state in `$global:MevrTour`). Afterwards, always: the game quit, the saves put back.
3. Inside: `mevr convo world on`, the stops, `mevr convo world off` (the file's mode again).

ME2/ME3 segment (each its own stretch):
1. `prep.ps1 -Holder <h> -Game LEn -RealHeadset -Tag tour`: no game running, the ASI installed, the run lock taken with
   `restore.ps1 -RealHeadset` as its restore, the profile (the saves), the game's Config and Win64 backed up and hashed, the
   session recorded with `realHeadset: true`. Nothing deployed, no loader copied, no setting written, no fake headset.
2. `launch.ps1 -RealHeadset`: through Steam on the owner's runtime (no SteamVR wait); ME3's ready line is the renderer's own.
3. `mevr convo world on`, the stops, `mevr convo world auto`.
4. Always, in a `finally`: `finish.ps1 -RealHeadset` (stop the game, `restore.ps1 -RealHeadset`: every root back hash for
   hash, files the run made moved aside, no fake headset to turn off, the lock released).

Per stop (`Present-Stop`):
1. `seq` + 1; a stale `answer.json` deleted; `stop.json` with `state: loading`.
2. Reach. ME1: a conversation still playing ended (`mevr convo end`), then `conversation-from-save.ps1 -All -Career John02
   -List <sample> -FirstSlot 80 -Only <slot> -StartOnly` (QuickSave, the save's bytes over the quicksave, QuickLoad, its first
   action fired; it returns when the scene plays): `ready`, or `not-started` if nothing came of the action in 25 s.
   ME2/ME3: a conversation still playing ended on ME2 (`mevr convo exit end`; ME3 has none), the fixture written if any,
   `load.ps1 -RealHeadset -Save <save>` (the native load; a wheel the save lands on gets reply 0), `game-watch.ps1
   -UntilWorld`, the route lines, the before lines, the face (`set <PlayerController class> Rotation (Pitch=0,Yaw=<units>,
   Roll=0)`, units = degrees x 65536 / 360). No replay is played: it would take the head pose from the real headset.
3. The answer awaited, once a second: `answer.json` with this stop's `id` and `seq`; meanwhile (ME2/ME3) the starts in turn:
   `a` sets `state: press-a` and waits `-PressASeconds` (45) for the owner's A; `fire:` runs `mevr instances <class>
   <object>` and `mevr activate 0 <input>` and waits `-BeginWaitSeconds` (12); `wait` waits 20 s. A begin is the mod log's
   `conversation world: conversation N (<name>) begins: <mode>` or `conversation world: moment N:` after the starts began
   (the log read from its length then). A begin sets `ready` (with "Another scene began" if `<name>` lacks `expect`); no
   begin after every start sets `not-started` (a late A still counts). The game gone ends the tour.
4. `problem` with `report: true`: the inbox folder whose `report.json` description starts `[tour:<id>]` is waited for
   (`-ReportWaitSeconds`, 120; a Save's zip in `reports\` otherwise), then `mainmenu.request` `close`.
5. A line appended to `verdicts.jsonl`: `{stop, game, key, kind, index, seq, answer, state, began, message, report, at,
   reachSeconds, answerSeconds, auto, gameGone}`.
6. `run-lock.ps1 -Extend` (15 minutes from now, capped at the hour); within 5 minutes of the hour the tour ends after the
   stop (`-From` resumes). `again` shows the same stop once more (a new `seq`); `end` ends the tour.

The heartbeat: one runspace of the driver's process writes `stop.json` (temporary file, then `File.Replace`), at once when
the stop changes and every 15 s otherwise, so a load or a launch that blocks the script for minutes keeps the menu's stop
fresh. The driver deletes `stop.json` and `answer.json` at its end.

The test mode, `-Test`: the fake headset and this checkout's builds instead (ME1: `fake-headset-session.ps1` deploys
`build-mono`; ME2: `prep.ps1 -BuildDir build-trilogy`; ME3 adds `-RendererPreview`), everything put back after.
`-AutoAnswer 'menu:good,again,menu:problem,good,end'` answers each presented stop in turn `-AutoAfterSeconds` (6) after it
settled: a plain answer is written as the menu writes it; `menu:<answer>` opens the menu (`mainmenu.request` `open tour`) and
presses the button (`press tour-good`...; `menu:problem` presses Problem then Only mark it; `menu:report` Problem then Send).
If the menu gives no answer in 40 s the driver writes it and logs "the menu gave no answer" (the check failed). When the list
runs out the tour ends.

## 6. The menu

docs/systems/main-menu.md "The headset tour's Tour section": the section, the files' fields, the freshness rule (heartbeat
under 90 s and the driver's process alive, only with the request files read), the answer written through a temporary file
renamed over `answer.json` (`MoveFileExW` with replace and write-through, retried on a sharing error), the report's tag.
The rules (`ParseStop`, `AnswerJson`, `Fresh`, the texts) are `core/vr/HeadsetTour`, unit-tested in
`tests/HeadsetTourTests.cpp`; `plugin/HeadsetTour` reads and writes the files; `MainMenuSettings` binds them (`tour_*`
fields of `core/vr/MenuSettings`), `MainMenu` opens on the Tour section while a tour runs. No HostServices change; the host
is not hot-reloaded, so the owner needs an installed build that has it.

## 7. What was checked, and how

- Offline: `mevr-tests` (HeadsetTourTests: the stop's parsing and refusals, text cleaning, the answer's JSON, freshness,
  state texts, the menu fields), ctest `mevr-headset-tour` (`headset-tour.py self-test`: the choice per kind and hold, the
  stop's reach from a route, hand lists, the sweep's candidates, `--max`, the summary and its checklist proposals), the
  runners' own tests (`test-session.ps1`, `test-load.ps1`: a real-headset stretch is its own mode on either game; a
  real-headset session loads only with `-RealHeadset`). `mevr-menu-preview`: `section-tour.png`,
  `section-tour-loading.png`, `section-tour-answered.png`, `section-report-tour.png` looked at.
- `tools\headset-tour.ps1 -Tour <plan> -Plan` on a real plan (15 stops): every stop's save, route, place and starts as
  planned; the stops grouped by game in the plan's order.
- On the fake headset (section 8): ME1's three stops and ME2's two, every answer through our menu, the report, the put-back.
- Not checkable without the owner: the real headset's path (SteamVR or Link as the owner runs it, the owner's A, the
  owner's eyes on the scenes, the menu read in the headset). notes/headset-checklist.md section 1.

## 8. The fake-headset check (done 2026-12-03)

Run on 2026-12-03 after the rebase onto main (5d9016b3), this branch's `build-mono` and `build-trilogy` built and ctest 105/105:

| Part | Run | What it showed |
|---|---|---|
| ME1, 3 stops | `tour\20261203-213530` | Stop 1 (the council, slot 80) began 2 s after its action; `menu:good` pressed Good in our menu (mod log `main menu: request file: pressed tour-good`). Stop 2 (Opold, slot 82): `again` played it a second time, then Problem / Only mark it. Stop 3 (Wrex, slot 84) did not start (`nothing came of the action in 25 s`: the save's plot, not the driver), was shown as not-started with "Nothing began...", and `menu:report` sent a report tagged `[tour:LE1:jug20_wrex]` into the inbox (moved into the run folder after). No "the menu gave no answer"; `stop.json` gone; 3 saves restored, the installed build put back (0.5.0+219b68ba28 again), the lock released. |
| ME2, 2 stops | `tour\20261203-214455` | Veetor's door (fixture slot 997) and the Normandy's starter (Save_0036) loaded with exact descriptors, A offered 8 s, then the level's start fired: both began in the world, first person. Good, then End; `finish.ps1`: 0 differences, the lock released. |

Two driver bugs found and fixed in the same landing:

1. **The ME1 segment never started**: the command for `fake-headset-session.ps1` was assigned to `$inner`, which PowerShell
   reads as the parameter `$Inner` (names ignore case), whose `ValidateSet('', 'LE1')` refused the text. Renamed
   `$innerCommand`. A tour that stops on an error now exits 1 (it said 0).
2. **The player was never put at the scene's place on ME2**: `mevr setloc` at the route's stand point plus 40 units answered
   `SetLocation ... returned false` on both stops (the pawn's cylinder touched the floor or something standing there), so
   the owner would have started where the save left Shepard (2.5 m and 20 m off). `Put-Player` now tries the spot 50 and
   110 units higher, then steps toward where the pawn stands (15, 30, 50 % of the way); the rerun put Shepard 0.8 m short
   at Veetor's door and 3.0 m short on the Normandy. When every try fails and the player is 1.5 m or more off, the stop's
   message tells the owner how far ("You start N m from the scene's place: walk up to it..."). The Normandy's stand point
   refused at every height: something stands on it. Better stand points come from the route's walk (scene-reach), not the
   tour.

For a real tour, plan ME1 with stops a save is known to start (stop 3's sample was not): `--only-started` for the sequels'
routes, and for ME1 the scenes the audit set or a sweep has played.

The check as it was run, step by step (no person needed):

1. `tools\mevr-status.ps1`: no game, the lock free. Take it in the background:
   `tools\le2-halcyon-run\run-lock.ps1 -Take -Wait -Holder tour-lane -Note "headset tour driver check"`.
2. Builds of this branch in the checkout that runs it: `build-mono` (ME1 is deployed from it) and `build-trilogy` (ME2).
3. The test tour: `python -I tools\headset-tour.py plan --keys LE1:moment_sta70_02captain_dsg_sarencouncil,LE1:ice20_opold,LE1:jug20_wrex,LE2:profre_veetor_door_d,LE2:noras_starter_h --out <scratch>\tour-test.json`
   (the ME1 saves John02_80, 82, 84 and the ME2 fixture `freedoms-progress-before-veetor.pcsav` were on the machine).
4. ME1, in the background: `tools\headset-tour.ps1 -Tour <scratch>\tour-test.json -Games LE1 -Test -Holder tour-lane
   -AutoAnswer 'menu:good,again,menu:problem,menu:report'`. Expect in `tour\<time>\verdicts.jsonl`: stop 1 good (pressed in
   the menu), stop 2 again then problem (Problem, Only mark it), stop 3 problem with `report: reports\inbox\<stamp>-LE1`
   whose description starts `[tour:LE1:jug20_wrex]`; no "the menu gave no answer" in `driver.log`; the mod log's
   `headset tour:` and `main menu: request file: pressed tour-...` lines; after the run the saves and the installed build put
   back (the session folder's lines), `stop.json` gone, the lock released. Move the test's report folder out of the inbox
   into the run folder afterwards (it is the test's, not the owner's).
5. ME2: `-Games LE2 -Test -Holder tour-lane -AutoAnswer 'menu:good,end' -PressASeconds 8`: stop 1 (Veetor's door) shows
   `press-a` for 8 s, then fires its starts until the begin line; stop 2 ends the tour; `finish.ps1` restores (its lines in
   the driver's output).
6. The results: the table above.

## 9. What the tour does not use, and what it would want

- `tools/scene-reach.ps1` (not edited): its walk-up (`conversation-walk.ps1`, the stick by replays) is a fake-headset tool;
  the tour puts the player at the stand point instead and lets the owner walk. Its new `-Plays`, `-ApproachM`, `-RunId` and
  `-EyeBurst` are not needed by the tour. A route's `approach.path` is ignored.
- `tools/sequel-conversation-audit.ps1`, `conversation-walk.ps1`, `conversation-sweep.ps1`: not called (the audit set's
  entries are read as data).
- Would help: scene-reach writing the begin's conversation name into `results.jsonl` (the tour checks `expect` against the
  route's `name` now), and the scene sweep marking in `tour-candidates.json` which arrival it used (a candidate whose route
  the sweep changed is looked up by key here).
