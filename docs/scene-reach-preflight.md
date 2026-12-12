<!-- SPDX-License-Identifier: MIT -->
# Check a conversation before a capture

Use the existing sequel scans and ledger to inspect each start separately.
The command prints one private JSON record per scene and neither reads
saves nor sends game requests. Keep the output local.

```powershell
python -I tools/scene-reach.py preflight --game LE2 --scene procer_vixen_briefing_d twrvxl_main_contact_d twrvxl_oldfriend_d
python -I tools/scene-reach.py preflight --game LE3 --scene citapt_miranda_m citcas_miranda_m
```

1. Check the selected owner, originator and event. Compare alternatives
   before using a different trigger. An unresolved owner target needs
   inspection before relying on a direct interaction. The ledger's cast
   and squad count predict participants. Verify their presence at runtime.
2. Follow the ordered steps on the selected path only. Each plot check
   gives its class, index when available and output along that path.
   Conditional and state indices belong to different namespaces.
   Never translate either into a plot integer write. The scanner follows
   one upstream path per start, so missing checks cannot prove readiness.
3. Compare the authored start input with the planned fallback. Input
   numbers alone do not establish their semantics. Direct activation
   still uses the runner's existing input zero. Use `-NoFallback` on a use
   or touch route to test normal interaction. Record the actual start
   method separately from the planned start, then check the final mode
   and the recording after a verified load.

The command takes the same `--near-scene` and `--route-stand` overrides as
the route planner. The normal runner's `-Plan` also displays the selected
chain. Preflight never marks a route ready. `no-start` means the census
has no binding. `refused` keeps the runner's exclusions.

## Offline replay on 2026-12-12

With navigation disabled and no arrivals, the selector was checked against
463 ME2 and 602 ME3 conversations with an allowed start. Of those, 142
and 218 had multiple starts, 169 and 264 selected paths had plot checks,
and 28 and 11 lacked a chain reaching the start. Only the two ME2
briefings changed selection. Both previously combined a ledger interaction
aimed at a person with a fallback through a door. A unique owner activation
in the same package now supplies the fallback when the ledger's tag and
level position agree. Ambiguity leaves the existing ranking intact.

* Miranda's briefing has four starts. Its direct activation takes the false
  branch of a local boolean comparison. The door's state check and random
  switch are on a separate path. The spent-points check documented in
  [tutorial gates](../research/le2-tutorial-gates.md) concerns the exit.
  Test the owner interaction before changing any fixture state.
* The loyalty contact uses a quest giver, one predicted squad slot and
  a nested sequence's success branch. Check that cast before retrying.
  The Niket start lacks a traced upstream event. Retain the cinema result
  until a mission arrival demonstrates player presence.
* The apartment and casino use remote events with a tagged owner.
  The apartment path has a gate and a state check. The casino path includes
  visibility and streaming steps. Check the event and actor availability
  before trying to start from the end of either chain.

Evidence comes from `conversation-scan/Scan.cs` (`Upstream`),
`scene-ledger.py` and `scene-reach.py` in `tools`. See the
[recorded coverage](first-person-director-plan.md) for the original runs.

## Live check on 2026-12-12

The verified ME2 state-120 fixture targeted Miranda at 1.4 m. The normal
interaction and both scripted attempts on the NPC chat branch produced no
conversation or stance samples. The log confirmed activation of the local
boolean comparison and the conversation start. This establishes routing
only. The controlled tests below isolate two entry conditions. The door's plot checks
do not establish that the NPC chat is available. The other briefing still
needs its own runtime check. The protected session restored with zero
differences.

## Test a starting list against hypothetical flags

Use a fresh plain scan for direct story boolean sources. Older scans still
describe entry gates but omit the variable behind a local comparison. The
command reads package metadata only. Assumptions never change a save,
the game, or the selected route.

```powershell
& $scanner $le2Cooked $newScan --game LE2 --only Procer_350BriefRoom --lex-dir $lex
python -I tools/scene-reach.py preflight --game LE2 --scans $newScan --scene procer_vixen_briefing_d --assume-bool 2247=1 2249=0
```

Read `startingEntries` in authored order. Under the first-passing-entry
model, an unknown earlier gate and a later passing gate can both remain
`possibleFirst`. Function gates remain unknown even when a boolean has
the same index. A reply link is a candidate edge, without evidence that
a reply wheel opened. A path's `assumptionConflicts` identifies direct
boolean outputs inconsistent with the scenario. The comparison assumes
the flags remain constant. It cannot model intervening writes or infer a
different event path.

### Briefing evidence from the ME2 scan on 2026-12-12

The NPC interaction's comparison reads story boolean 2247. The false
output leads to the start marked `noGestures`. The sequence inspection
(`--sequence BioD_Procer_350BriefRoom:NPC_Chats`) also shows a true branch
checking 2249. Its false output goes to a different conversation start.
The nearest-event scan alone misses that alternate incoming edge.

| 2247 | 2249 | Predicted first entry | Outgoing reply links |
|---|---|---|---|
| Clear | Clear | 20, ambient | 0 |
| Clear | Set | 0 | 4 |
| Set | Clear | 13 | 4 |
| Set | Set | 0 | 4 |

All four combinations were checked offline against the plain scan and
the starting list independently inspected with the hands census. The base
fixture has both flags clear. Its lack of a recording cannot prove entry 20.

### Controlled checks with the normal interaction

For one direct LE2 fixture and one play, pass a private `le2-save.py prepare`
recipe to the protected runner. Use the base file's SHA256 as
`expected_input_sha256`, require both booleans false in `expect`, and
set `plot.booleans.2247` true in `set`. For the second run also set
`plot.booleans.2249` true. Keep the source and both receipts private.

```powershell
powershell -NoProfile -File tools/scene-reach.ps1 -Game LE2 -Scene procer_vixen_briefing_d -NoFallback -FixtureRecipe $recipe -Plan
```

Planning checks the route, recipe file hash and vacant slot. Only run
without `-Plan` inside a protected LE2 session with its `-Holder`. Preparation
validates the recipe and writes a fresh temporary save. The reach result
records the recipe hash. Use a separate restored session for each scenario.

On 2026-12-12 both reached Miranda by walking and pressing A. Both played
in first person. With only 2247 set the recording opened at entry 13
with four cards (12–15). With both set it opened at entry 0 with **only
reply 11** on the wheel despite four graph links. Count available choices
from the live wheel. The two opening predictions held. A naturally
progressed save is still needed to check the full story state and which
additional conditions control those choices.

## Select the next recording

Use a private corpus from `scene_corpus.py --compare-all`. Leave off
`--scene` and `--walk` to rank all matched conversations for one game.

```powershell
python -I tools/scene-reach.py branches --game LE2 --corpus $corpus --scene procer_vixen_briefing_d --walk $opening $reachLog --out $newFolder
```

Repeat `--walk` for each verified play. Supply its opening stance file
and single-run reach transcript containing the cards and final result.
Check load and restore receipts separately. The tool checks the game,
conversation, time window and corpus membership. It associates wheel
observations by opening and earlier picks. A different fixture or path
can change what is offered. Use observations from comparable builds.

`branches.json` has one best route per scene in `shortlist`, alternatives,
unresolved targets and search limits. The search requires earlier ordered
gates to fail, combines direct boolean constraints and stops at unknown
conditions. It treats booleans as constant. Scripts or transitions can
invalidate that model (`possibleStateChange`). It skips loops, merges
equivalent search states and caps the search at 4,096 states per scene.
Gain counts missing speaking entries on one path. Alternative paths can
overlap. No route here establishes physical access or first-person mode.

The planner prefers previously offered cards, then graph predictions,
then possible submenu topics or other unseen cards. Within each group it
prefers more new entries, fewer picks and fewer assumptions. Only a
route with observed cards, no repeated pick and no additional downstream
boolean requirements can produce a runner file. Pass the output folder
as `-FlowPlans` with `-Picks cover` on the matching protected fixture.
The runner ranks available cards and may diverge. Confirm the recorded
entry before refreshing coverage. The planner never writes saves.

### Investigate probes on development ME2

The three unobserved opening links in the second briefing were all
Investigate topics. The active native wheel can exclude topics until
the submenu opens. To test this case add `--probe-menu` to the one-scene
command with its recorded walk. This explicitly requests an experimental
plan for the **first wheel only**. Check the opening and assumptions in
the generated file before using the corresponding fixture with `-FlowPlans`.

The LE2 development command `mevr thespian investigate <reply index>`
requires a matching off-wheel topic and the native Investigate slot.
It asks the movie to navigate to that slot. It never queues the topic.
The runner rereads the cards and requires the requested reply to be
selectable before picking. If navigation fails it leaves the wheel alone.
Later wheels use the ordinary coverage policy. A topic seen after menu
navigation stays separate from main-wheel evidence in future plans.

On 2026-12-12 the follow-up opened at entry 0 and the menu exposed replies
0, 4 and 7. The runner picked 0, then 1. At the third wheel reply 4 was
outside the active menu. The runner selected 2, then 11. Recorded entries
1–4 count toward coverage. The projected entries 5 and 6 remain open.
