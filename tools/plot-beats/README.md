<!-- SPDX-License-Identifier: MIT -->
# Plot beats: a career's save with a scene's plot values

A beat file (`mevr-le1-rewind 1`, the format `tools/le1-save.py diff --rewind-out` writes) is a list of plot bools and ints.
Use it to play a conversation whose lines the career hasn't unlocked yet. `tools/le1-save.py write --rewind <beat>` puts its
values on a copy of a save. `tools/conversation-launch.ps1 <conversation> -Save <career save> -Rewind <beat>` does the same at the
conversation's place, loads the result and fires the start. The game picks the conversation's branch by these values. Only plot
ids are kept here, never game text or code.

| Beat | Conversation | Lines it opens | Needs on the career |
|---|---|---|---|
| `le1-romance-ashley.json` | `cha00_humanfemale_ashley` (the starting reply's E326, `F931`) | the culmination; acted-on lines E357, E361, R471, R474 | a male Shepard with Ashley in the squad |
| `le1-romance-liara.json` | `cha00_asari_liara` (starting entry E42, `F934`) | the culmination; acted-on lines E53, E60, R65 | Liara rescued (`hench_asari` in the squad; bool 2364) |

## Playing one (ME1, the game running with the mod, `[Debug.LE1] requests = 1`)

1. Load any save of the career (for example John00, level 41: it has Liara and Ashley in its squad).
2. Run, for example:
   `tools/conversation-launch.ps1 cha00_asari_liara -Save John00_96 -Rewind tools/plot-beats/le1-romance-liara.json`
   The launcher first backs up the Save folder to `%LOCALAPPDATA%\MEVR\save-backups`. It then has the game write a quicksave,
   writes the beat's save over that quicksave and QuickLoads it. It streams in the Normandy locker chunk, puts Shepard in front of
   the love interest and fires the start.
3. Afterwards, `tools/conversation-launch.ps1 -RestoreSaves` puts the Save folder back. The quicksave held the beat's plot, and
   the game autosaves on its own.

## Making a beat

1. Scan the conversation's level with gates: `tools/conversation-scan <Cooked> out.jsonl --hands-census --only NOR10 --game LE1`.
2. Use `python -I tools/plot-beats/dialogue-path.py out.jsonl <conversation> E<n>` for the route from a start to the line, with
   each node's gate. Use `... S` for the starting entries in order, and `... R<n> --next` for a reply's next entries. The game plays
   the first entry whose gate passes, so a beat must also fail every gate listed before the one it opens.
3. Read each conditional with `conversation-scan <Cooked> f.txt --script BioAutoConditionals.F<n> --only PlotManager --game LE1`.
   Keep that output local: it is decompiled game code.
4. Write the beat. Check it with `tools/le1-save.py write <save> <scratch copy> --rewind <beat>` and `tools/le1-save.py plot`.
