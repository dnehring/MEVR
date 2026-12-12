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
only. Next inspect the local boolean's source and the conversation entry
conditions against a naturally progressed arrival. The door's plot checks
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
the starting list independently inspected with the hands census. The
unverified fixture may have reached an ambient entry. No observed flag
values establish this. Next use a naturally progressed arrival after the
Illusive Man call and before the Miranda follow-up. Verify 2247 set and
2249 clear, then use A with `-NoFallback` and check for entry 13, the owner,
and actual first-person samples. A direct fallback to the false branch
would conflict with this setup. The integer plot command does not apply
to story booleans.
