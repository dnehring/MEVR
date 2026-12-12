---
name: game-data-census
description: Answers questions about ME1, ME2 and ME3's content offline, with no game running, by reading the player's own installed game files (packages, 2DA tables, Coalesced config, talk tables) through tools/conversation-scan (C# over Legendary Explorer's library) and the Python sorters behind it - every conversation and its kind or first-person verdict, which classes have a power and its numbers, which scenes have Shepard's hands doing something, every level cutscene, every wheel and reply line, ladders and cover moves, a class's or a script function's data - and turns the answer into a generated, identifiers-only table when the mod needs one. Use when a question is "which / how many / every ... in the game", when a rule must be derived from the data rather than typed per scene, when a committed generated table (classes.json, SceneActionTable.inc, ActedOnTable.inc, ConversationPresence.inc, cw::FlowEntries, GameNames.inc) must be regenerated, or after a game update.
---

# Reading the games' content offline

One scanner, `tools/conversation-scan` (C#, LegendaryExplorerCore, GPL-3.0, fine to link), opens the installed packages read-only
and writes JSON lines; a Python tool per question sorts them. No game, no save, a few seconds to a minute per game.
Its README (`tools/conversation-scan/README.md`) is the reference for every record; this is the map.

## The rules for the outputs

- **Everything the scanner writes is the player's game data** (names, text, numbers, script, paths): write it under `scratch\`
  (gitignored), **a NEW file each time** (`--game LE2` requires a new file outside the package folder; do the same for every game).
- **Commit only identifiers or generated tables** (class paths, power names, talent IDs, conversation keys, times):
  `tools/qa-combos/classes.json`, `src/core/vr/SceneActionTable.inc`, `ActedOnTable.inc`, `ConversationPresence.inc`,
  `src/core/voice/GameNames.inc`, `cw::FlowEntries`/`IsSetPiece`. **Never** commit or quote dialogue text, decompiled script
  (`--script` output is game code), audio, art, dumps or raw scans. No near-whole reconstructed game code in notes.
- **Rerun after a game update** (`notes/game-inventory.md` changes) and regenerate the committed tables from the new scans.
- Closed binaries (e.g. the ME2VR download) are never decompiled or run; their READMEs and configs are fair game. Merge mods:
  `tools/extract-m3m.ps1 -Path <mod.m3m> -OutDir scratch\<new>` (read-only on the input).

## Build the scanner privately

Legendary Explorer's nightly lives in `mod-manager\ME3TweaksModManager\data\ExternalTools\Legendary Explorer (Nightly)` (the
csproj finds the main checkout's from a worktree). Build into a new private folder, not over another agent's scanner:

```powershell
dotnet build tools/conversation-scan/ConversationScan.csproj -c Release -o <private-build> -p:LexDir=<lex-directory> -p:BaseIntermediateOutputPath=<private-absolute-obj-directory>
<private-build>/conversation-scan.exe --self-test --game LE2 --lex-dir <lex-directory>
python -I tests/ConversationScanTests.py --scanner <private-build>/conversation-scan.exe --lex-dir <lex-directory>
```

Running it with no arguments prints every mode. `<cooked>` is a game's `CookedPCConsole`; `<BioGame>` its `BioGame` folder
(base and every `DLC\*\CookedPCConsole`). `--game LE1|LE2|LE3` (LE1 default), `--only <file text>`, `--threads n`.

## Which mode answers which question

| Question | Scan | Sort with |
|---|---|---|
| Every LE1 conversation, its kind, first-person verdict, flow, catalogue | `conversation-scan <cooked> scratch\convo\scan.jsonl` | `python tools/conversation-scan.py scan.jsonl [--list framed\|walks\|stage\|remote\|free\|ambient] [--csv out.csv] [--verdicts] [--set-pieces] [--flow] [--flow-list] [--catalogue <file>]` |
| Sequels' conversations with no place for the player | plain scan with `--game LE2`/`LE3`, base and each DLC | `python -I tools/conversation-presence.py --game LE2 <scan.jsonl> [<dlc scan.jsonl> ...] [--write]` |
| Powers: families, aim, numbers per rank, evolutions, effects | `conversation-scan <BioGame> scratch\power-census\le3.jsonl --power-census --game LE3 --threads 6` | `python tools/power-census.py families le3 [--all] [--json ...]`, `show le3 SFXPowerCustomAction_Warp` |
| Which class has which power (QA table) | the three power censuses in one folder | `python tools/qa-combos/classes.py <census folder> [--out tools/qa-combos/classes.json]` |
| Scenes where Shepard's hands act (drink, press, take, salute...) | `conversation-scan <BioGame> scratch\hands-census\le3.jsonl --hands-census --game LE3 [--threads 4]` | `python tools/hands-census.py summarize <le1> <le2> <le3> --out scratch\hands-census`, `show`, `names <scenes.jsonl> drink` |
| The scenes the player performs (generated table) | hands census | `python tools/scene-actions.py table <le2> <le3> [--kinds drink] [--write]` |
| Scenes where someone acts on Shepard (to the 3D screen) | hands census | `python tools/acted-on-scenes.py table <le1> <le2> <le3> [--write]` |
| Every ME1 level cutscene (director track), its kind | hands census `--game LE1` | `python -I tools/scene_data.py rebuild --games LE1 --only cutscenes` (into `%LOCALAPPDATA%\MEVR\scene-data\le1\cutscene`; any game) |
| Every wheel, card and reply line (Thespian), names list | `conversation-scan <cooked> scratch\thespian\lines.jsonl --wheels` (LE1 only) | `python tools/thespian-census.py lines.jsonl [--cases ...] [--vo-list ...] [--names]` |
| Recorded lines as WAV for a bench | `conversation-scan <ISACT folder> <out folder> --vo-extract <list.tsv>` (LE1 only) | `tools/thespian-vo-bench.py` |
| Ladders, cover move flags, traversal classes | `conversation-scan <BioGame> scratch\traversal\le3.jsonl --traversal-census --game LE3` | totals print and end the file |
| Where conversations' people jump: every line's start pop, the jumps inside it, the facings set at once, the re-stages, what the continuity layer leaves visible, the walk-ins it plays on the spot, the jumps past 3 m by kind (research/103) | `conversation-scan <BioGame> scratch\pose-census\le2.jsonl --pose-census --game LE1\|LE2\|LE3 --threads 6` (seconds; the animations from each conversation's own `BioDynamicAnimSet`s) | `python -I tools/pose-census.py run --game LE2 --census <it> --scans <plain scans> --doors <doors> --rigs <rig census>` (the distribution, after the layer, the play-next list; `walkins.csv`, `far.csv`), `scene <key>`, `calibrate --logs <...> [--trails <ring>]` (an ME1 session's `LE1MEVR.log` too); the ledger's rules: `scene-ledger.py run ... --pose-census <it> --rigs <...>` |
| Whose mesh each placed person is, its bone chain to the pelvis, the animation sets' rotation-only default (research/103 section 10) | `conversation-scan <BioGame> scratch\pose-census\le2-rigs.jsonl --rig-census --game LE1\|LE2\|LE3 --threads 6` (`rigpawn`, `rigmesh`, `rigdefaults`) | read by `pose-census.py --rigs` |
| One class's objects (with `--with-defaults` its default objects: the class defaults), a sequence, a script function, plot events | `--class-dump <Class> [--with-defaults]`, `--sequence <pkg>:<path>`, `--script grep:<text>` or `<Class.Function>`, `--state-events <ids> --only <pkg>`, `--references <names>` | read directly (LE3: `--script`, `--class-dump`, `--sequence` only) |
| Does ME2/ME3 have the engine names a module uses | none (LExSDKv2 headers as name lists) | `python tools/le2-name-audit.py [--game LE3] [modules...]` |

Examples straight from the README (LE2):

```text
conversation-scan <cooked> <new-functions.txt> --game LE2 --script grep:Interrupt --only SFXGame
conversation-scan <cooked> <new-sequence.txt> --game LE2 --sequence BioD_ProCer_100RezRoom:LS10_Reload_Heatsink
conversation-scan <cooked> <new-track.txt> --game LE2 --class-dump BioEvtSysTrackInterrupt --only BioD_OmgGrA_112Hangar_LOC_INT
```

## Traps

- A scan covers the folder given; it is not a mounted-game resolver. `hands-census.py summarize` approximates DLC precedence;
  elsewhere keep base and DLC outputs apart and say which was read. An empty or partial LE2 result exits nonzero: not a catalogue.
- Derive kinds **by rule from the data, never per scene** (each sorter's docstring and research note holds its rule:
  research/59, 70, 74, 75, 76, 81, 85, 86, 88). Change the rule in the tool and its tests (`tests/HandsCensusTests.py`,
  `SceneActionTableTests.py`, `ActedOnTableTests.py`, `ConversationSweepTests.py`), then regenerate.
- Authored data is not runtime proof: timings, reachability and what the game does still need the game (skill `fake-headset-run`).
- Report counts and identifiers; quote no dialogue (the copyright rule: at most one short quote, and none from game text here).
