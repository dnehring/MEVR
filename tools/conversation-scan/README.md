<!-- SPDX-License-Identifier: MIT -->
# Read-only conversation inspection

This tool reads installed packages with LegendaryExplorerCore and writes private research output. It does not launch a game, edit a package, prepare a save or prove native/VR behavior. Raw output contains game data and must stay outside version control. See [fixture acquisition findings](../../research/le2-fixture-acquisition.md) for candidate scenes and unresolved story dependencies.

LE1 remains the default. Explicit `--game LE2` enables bounded LE2 package inspection, checks each opened package's game identity, and adds LE2 conversation/interrupt information. It requires a **new output file outside the input package directory**, preventing ordinary accidental overwrite of package files or previous evidence. Keep outputs in a private directory without links into the installation. Failure or no results in LE2 scan/class/sequence modes returns a nonzero status; partial output after an error is not a complete catalog.

## Static dialogue geometry

`conversation-scan <CookedPCConsole> <new.jsonl.gz> --geometry <region.json> --game LE1|LE2|LE3`
reads a manifest with `packages` (explicit PCC filenames in the input
directory), `min` and `max` (world XYZ in cm). See the
[director workflow](../../docs/director-simulator.md#use-offline-geometry)
for region selection. Each selected package must match the game. Include
the persistent package and sublevels that provide imported meshes. Imports
require one full-path match across the selected files.

Each mesh carries the referenced asset path in `asset`. Keep `file` and
`component` with it to distinguish instances of the same prop. Older
regions need a fresh scan for `scene_props.py`.

The gzip stream contains region metadata, static mesh collision triangles
as base64 little-endian XYZ float triples, trigger brush hulls and final
counts. A missing footer invalidates the scan. The geometry is private
game data. Keep it under scratch and outside release or test fixtures.
The counters for absent references, unresolved imports and missing hulls
cover selected packages before spatial filtering. Some components provide
no explicit mesh. This scan does not reconstruct inherited references.

## Start prerequisites

Plain scans expose `noGestures` on starts with that flag set. A
`SeqCond_CompareBool` step in `via.chain` carries `storyBool` only when
the Bool link has exactly one reference to a directly indexed
`BioSeqVar_StoryManagerBool`. Missing fields leave the source unresolved.
See [scene preflight](../../docs/scene-reach-preflight.md) for the
ordered entry checks and hypothetical flag inputs.

## Speaker indices

The conversation, pose, hands and wheel readers share `Scan.SpeakerTags`. ME3 uses
`m_aSpeakerList` (names), ME1 and ME2 use `m_SpeakerList` (structs with `sSpeakerTag`).
Preserve slot order. Negative indices identify roles separately. ME3 scans made
before the 2026-12-12 correction can contain empty lists despite nonnegative graph
indices. Rebuild affected inputs before interpreting dialogue or party coverage.
The list covers alternative branches and cannot establish simultaneous presence.

## Build and check

Use .NET 10, the Windows desktop runtime and the locally installed LegendaryExplorer assemblies. `LexDir` points to the directory containing `LegendaryExplorerCore.dll`. Build into a new private directory rather than replacing another agent's scanner. The project references external assemblies without copying them into source control.

```powershell
dotnet build tools/conversation-scan/ConversationScan.csproj -c Release -o <private-build> -p:LexDir=<lex-directory> -p:BaseIntermediateOutputPath=<private-absolute-obj-directory>
<private-build>/conversation-scan.exe --self-test --game LE2 --lex-dir <lex-directory>
python -I tests/ConversationScanTests.py --scanner <private-build>/conversation-scan.exe --lex-dir <lex-directory>
python -I tests/ConversationSweepTests.py
```

`InspectionTests.cs` uses original synthetic property fixtures: string references, reply categories, node/transition IDs, high-precision timing, mismatched/missing arrays and sequence scope. No copyrighted dialogue or package binary is embedded. `ConversationScanTests.py` additionally accepts `--le2-cooked`, `--le1-cooked` and `--baseline-scanner` for read-only installed-corpus checks. Its generated output is temporary; these optional checks must report skipped corpus coverage when paths are omitted. The C++ runtime is unchanged.

## People and stage marks in the plain scan (all three games; research/98)

The plain scan also writes a `pawn` record for every placed pawn or stunt actor (`name`, `class`, `package`, `tag`, `at`, `yaw`)
and gives each `start` with a stage its `stageYaw` and `stageNodes`: the bones of the stage type's mesh (`BioStageType.m_Mesh`, a
skeletal mesh in the level's package), each `{name, at}` in the world (rest pose, turned by the stage's yaw, scaled by its
DrawScale, moved to its place). `Node1` is Shepard's mark (ME2: 30 of 30 measured to the unit). ME3's stages have no stage type:
since research/115 the skeleton is the stage's own mesh component's (`BioStage.m_pMeshComp`'s `SkeletalMesh`, on the instance or
its archetypes, cooked into the level's file), so ME3's starts have nodes too (918 of 918 staged starts). A talk-to stage on its
owner's place has its `Node2` there and `Node1` 1 m before it (48 of 49: Avina's measured 1 m in research/98), so the ledger's mark
is now the node, not its "1 m before the stage" estimate. `tools/scene-ledger.py` reads both (the scene ledger's predictor).
Since research/103 each node also has its `yaw` (the bone's X axis, flat, turned by the stage's yaw: a facing key's
`fOrientation` is taken from it).

## Pose census (all three games; research/103)

Where the people of the conversations jump (the continuity census). `tools/pose-census.py` computes the pops:

```powershell
conversation-scan <Game>\ME2\BioGame scratch\pose-census\le2.jsonl --pose-census --game LE2 [--only <file text>] [--threads 6]
python -I tools/pose-census.py run --game LE2 --census scratch\pose-census\le2.jsonl --scans <plain scans> --doors <doors dump>
python -I tests/PoseCensusTests.py
```

ME2 takes 6 s (1,136 conversations, 24,998 lines, 1,401 animations), ME3 17 s, ME1 75 s; English packages only (the lines live
there); a DLC's copy of a base conversation counts once.

| Record | What it holds |
|---|---|
| `conversation` | A `BioConversation`'s graph: `entries` (`exportId`, `speaker`, `listener`, `replies`), `replies` (`exportId`, `type`, `entries`), `speakers`' tags, `starting`; `package`, `folder`. No text. |
| `line` | A line matinee (the conversation's `MatineeSequence`, ME1's `m_pEvtSystemSeq`: `BioSeqEvt_ConvNode` `node` -> `SeqAct_Interp` -> `data`): `length`; `gestures` per actor (`BioEvtSysTrackGesture`: `actor` from `m_nmFindActor` or ME1's `sActorTag`, `startSet`/`startPose`/`startOffset`, each key's `t`, pose, gesture and transition set and anim, `rate`, `startOffset`, `endOffset`, `blendIn`, `blendOut`, `weight`, `transBlend`, `oneShot`, `chain`, `untilNext`, `snap`); `facings` (`BioEvtSysTrackSetFacing` keys: `t`, `node`, `ori`, `apply`); `cameras` (switch keys) and `cuts` (the director's). |
| `anim` | Each animation a line names, once: found in the conversation's own package's `BioDynamicAnimSet` (`m_nmOrigSetName`, its `Sequences`; an imported sequence from the first package that exports it); `length`, `frames`, `fps`, `step`; `pelvis` (x, y, z per sample: `God` -> `Root` -> `Pelvis` composed, the body mesh's component space) and `heading` at about 10 Hz, the last frame exact; `chain`; `links` (each chain link's own translation and rotation at the first and last frame); `linksAt` (the same at every sample: 7 numbers per link, for composing the pelvis on another mesh); `track0` (the set's root track); `rotationOnly` and `rotationOnlySet` (whether the set serializes the flag at all: absent, it is `Default__BioAnimSetData`'s, true on ME2); `translationBones`. |
| `summary` | Last line: packages, conversations, lines, animations, the ones named and not found, the chains seen, seconds. |

`--pose-probe <regex>` lists every export and import whose path matches, in every package (where a set or a sequence lives).

### Rig census (research/103 section 10)

`conversation-scan <BioGame> scratch\pose-census\le2-rigs.jsonl --rig-census --game LE2 [--only <file text>] [--threads 6]`: whose
mesh each placed person is, for `pose-census.py --rigs`. ME2 about 2 minutes (every package's tables indexed for the meshes and the
default objects).

| Record | What it holds |
|---|---|
| `rigpawn` | Each pawn or stunt actor placed in a level: `tag`, `class`, `package`, its body `mesh` (the instance's `Mesh` component's `SkeletalMesh`, else that component's archetype's, else its class default object's: `via`). |
| `rigmesh` | Each mesh named: `bones`, the `root` bone, `hasGod`/`hasRoot`/`hasPelvis`/`hasHead`, and `chain` (root bone to `Pelvis`: each link's `name`, `parent`, reference-pose `t` and `q`). |
| `rigdefaults` | `BioAnimSetData`'s and `AnimSet`'s class-default `bAnimRotationOnly`. |
| `summary` | Last line: packages, people, with a mesh, meshes read, how each mesh was found. |

## Hands census (all three games)

Which scripted scenes have Shepard's hands doing something the player could do with their own (research/74). The scanner
writes the facts, `tools/hands-census.py` classifies:

```powershell
conversation-scan <Game>\ME3\BioGame scratch\hands-census\le3.jsonl --hands-census --game LE3 [--only <file text>] [--threads 4]
python tools/hands-census.py summarize scratch\hands-census\le1.jsonl scratch\hands-census\le2.jsonl scratch\hands-census\le3.jsonl --out scratch\hands-census
python tools/hands-census.py show scratch\hands-census\scenes.jsonl WardsFlux
python tools/hands-census.py names scratch\hands-census\scenes.jsonl drink
python -I tests/HandsCensusTests.py
```

`<BioGame>` is a game's `BioGame` folder: its `CookedPCConsole` and every `DLC\*\CookedPCConsole` are read (or pass one
`CookedPCConsole`). Packages skipped: other languages' `_LOC_`, `_SND`, `_ART`, `_LIGHT`, `_T`, `Textures*`. It reads at below
normal priority with 4 threads (a game may be running; it only opens packages). The whole of ME1 takes about 20 s, ME2 30 s,
ME3 50 s; the JSONL is 70, 100 and 200 MB: keep it in `scratch\hands-census\` (gitignored).

| Record | What it holds |
|---|---|
| `scene` | One per `SeqAct_Interp` (level matinee or conversation line, `inConversation`) and per `InterpData` none plays (`orphanData`): `path`, `sequence`, `data`, `length`, the designer `comment` (level matinees only: a line's comment is its text and is never read); each group's `class`, `name`, `name:m_nmSFXFindActor` and `bound` (what the `SeqAct_Interp` gives the group's variable link: `var` class, find-by-tag tags, `objClass`/`obj`/`tag`/`meshes` of an object, `named` targets of a `SeqVar_Named`, `outer` for a `SeqVar_External`: what the enclosing sequence or its `SequenceReference` is given for that label, three sequences out); each track's `class`, `actor` (ME1's `sActorTag`, the sequels' `m_nmFindActor`), `anims` (`InterpTrackAnimControl` keys: `t`, `end` from the AnimSet's sequence length when the set is in the package, `anim`, `rate`, `loop`), `gestures` (`BioEvtSysTrackGesture` keys: `t`, the gesture, transition and pose sets and anims), `props` (every property of a track named for a prop, an attachment or a weapon: `BioEvtSysTrackProp`'s `m_aPropKeys` with `nmProp`, `pPropMesh`, `nmAction`, `bEquip`), `keyTimes`, move spans, director `cuts`, fades; `upstream` (the nearest events before it, with a use's originator and a conversation node's ID), `downstream` (what its outputs do, three actions deep), `siblings` (the attach, prop and weapon actions in its sequence, with what each variable binds). |
| `use` | A use event (`SeqEvent_Used`, `BioSeqEvt_OnPlayerActivate`, `BioSeqEvt_ArtPlaceableUsed` ...): its originator's class, name, tag and meshes, and the matinees within 12 actions of it. |
| `conversation` | A `BioConversation`'s lines by node: each entry's `nExportID` and speaker tag (`Owner` for -1), the replies' IDs (Shepard's lines); by list index (the game's `m_nCurrentEntry` and reply indices) `entryIds`, `replyIds`, each entry's replies (`entryReplies`, `ReplyListNew`'s `nIndex`) and each reply's next entries (`replyEntries`); each node's gate and transition (`entryGates`, `replyGates`: `cond`, `param`, `fn` for a conditional rather than a plot bool, `transition`) and the `starting` list (read by `tools/plot-beats/dialogue-path.py`). No text. |
| `classes` | Last line: the packages read, failures, seconds, the folders, and every sequence/interp class's export count (how each game names its prop and attach actions). |

`hands-census.py summarize` keeps one copy of a package's scene (a DLC's over the base game's, the later DLC folder over an
earlier one: an approximation of the mount order), and writes `scenes.jsonl`/`scenes.csv` (every scene with Shepard: how he is
bound, his animation windows, props, what else the scene drives, kind, confidence, the names that drove it, `pauseAt`),
`uses.jsonl` and `summary.json`; the rule is in its docstring and research/74.

## Traversal census (all three games)

What whole-body moves a game's packages carry (research/81): ladders with their two ends and height, the cover slots' move
flags per package, the classes named for a move, objects named for a ladder or a climb (scripted ladders), the move classes'
definitions. Same folders as the hands census, but art packages are read too (ME3 keeps ladders in `BioA_` packages):

```powershell
conversation-scan <Game>\ME3\BioGame scratch\traversal\le3.jsonl --traversal-census --game LE3 [--only <file text>] [--threads 6]
```

ME1 9 s, ME2 18 s, ME3 23 s; the totals print to the console and end the file (`summary`). Game data: keep it in scratch.

## Navigation graph (ME2 and ME3)

Which traversal moves a level requires (research/81 section 9), by rule from its AI navigation: the persistent level and
every package it streams, transitively (LevelStreaming's `PackageName`, a `BioTriggerStream`'s states' chunk names; a DLC's copy
of a package replaces the base's), every placed NavigationPoint and ReachSpec, cross-package ends resolved by `NavGuid`:

```powershell
conversation-scan <Game>\ME3\BioGame scratch\nav\proear.jsonl --nav-graph BioP_ProEar --game LE3 [--with-nodes] [--threads 6]
```

The floor (ReachSpec, ForcedReachSpec and the cover moves that stay on the floor: SlotToSlot, CoverSlip, CoverTurn, SwatTurn)
joins nodes into walking regions (a spec joins both ways when its reverse exists, it rises at most 64 units or its slope is at
most 0.7, else it is a one-way drop; a gap jump's own plain spec is the jump; a node no floor spec reaches joins the nearest
floor node of its package within 300 units flat and 64 up or down). Each traversal spec (MantleReachSpec as `vault` or, with
`bClimbUp`, `climbUp`; `gapJump`, `ladder`, `jumpDown`; the AI's `aiClimbWall`, `aiLargeClimb`, `aiLargeMantle`) becomes a
`crossing` record with its `verdict` (`walk`: the floor reaches its end; `move`: only with another kind of move; `kind`: only with
this kind) and its `need`: `bridge` (the moves between its two regions are the only link between two parts of at least 20 plain
nodes each), `unpathed` (an end's region has no plain node: a move placed on a stretch with no navigation), `perch` (it leads to a
small region off the way), `alternative`, `optional`, `ai`. Also `package`, `region` (5 nodes or more, or touched) and `summary`
records (a mission's whole script: `--mission-graph <BioP_package>` and `--plot-events`, for [mission saves](../../research/135-me3-mission-saves.md)); `--with-nodes` adds a `node` record per nav point. ME3's first hours read in 4 s each. Game data: keep it in scratch.

## Power census (all three games)

Every power the packages and config define (research/86): each class with its parent, every package's copy of a
power-like class's default object, ME1's talent and power 2DA tables, the power sections of Coalesced (ME3's tuning
lives there) and the English names behind their string references (talk-table redirects followed). `tools/power-census.py`
sorts them into families with their attack fields, numbers, evolutions and effects:

```powershell
conversation-scan <Game>\ME3\BioGame scratch\power-census\le3.jsonl --power-census --game LE3 [--threads 6]
python tools/power-census.py families le3 [--all] [--json scratch\power-census\le3-families.json]
python tools/power-census.py show le3 SFXPowerCustomAction_Warp
```

ME1 9 s, ME2 15 s, ME3 23 s. Game data (names, numbers, asset paths): keep it in scratch.

## Class census (all three games)

Which packages hold which classes (research/90, the sequels' vehicles and mounted weapons): one JSON line per package entry,
export or import, whose class (or, for a class object, its own name) matches a case-insensitive regex, with `package`, `dlc`
(the DLC folder or `base`), `kind`, `class`, `path` and an export's `archetype`. Default objects are left out.

```powershell
conversation-scan <Game>\ME3\BioGame scratch\veh\le3.jsonl --class-census "vehicle|turret|atlas|possess" --game LE3 [--only <file text>] [--threads 8]
```

ME2 24 s over 6,543 packages. Follow a hit with `--class-dump <Class> --only <package>` for its properties (`--with-defaults`
keeps the class's default objects too, `Default__BioPawn`: a component template's archetype chain ends in its class default;
research/23 section 10.8 read the player pawn's collision flags so on all three games). Game data: keep it
in scratch.

## LE3 sequences

`--sequence <package>:<text>` reads ME3's level sequences as ME2's (since research/81 section 9: the cover and tutorial checks of
ME3's first hours): `conversation-scan <ME3 cooked> <new.txt> --game LE3 --sequence BioD_ProEar_200:Seq_Tutorials`. Its other
inspection modes (state events, wheels, audio, references) stay refused. Game data: keep it in scratch.

## LE2 commands

Pass the installed LE2 `CookedPCConsole` directory as `<cooked>`. Choose a new private output for every command; pass `--lex-dir` if the build's recorded path is unavailable.

```text
conversation-scan <cooked> <new-mechanic.jsonl> --game LE2 --only BioD_OmgGrA_112Hangar_LOC_INT
conversation-scan <cooked> <new-track.txt> --game LE2 --class-dump BioEvtSysTrackInterrupt --only BioD_OmgGrA_112Hangar_LOC_INT
conversation-scan <cooked> <new-sequence.txt> --game LE2 --sequence BioD_OmgGrA_112Hangar_LOC_INT:Node_Data_Sequence
conversation-scan <cooked> <new-reload.txt> --game LE2 --sequence BioD_ProCer_100RezRoom:LS10_Reload_Heatsink
conversation-scan <cooked> <new-functions.txt> --game LE2 --script grep:Interrupt --only SFXGame
conversation-scan <cooked> <new-events.json> --game LE2 --state-events 4551 --only Startup_INT
```

The default JSONL scan retains existing record kinds and graph adjacency. In LE2 mode it additionally emits:

| Record/field | Meaning |
|---|---|
| All records: `game`, `packageSha256`, `packageFile`, `exportIndex` | Selected/verified package game, actual file hash, full source path and package-local export index. Existing `package` names the package. The private source path distinguishes base/DLC copies; it does not assert mounted precedence. |
| Conversation node `text` | Numeric `StringRefProperty` ID, with integer-property fallback; this is a reference, not resolved dialogue text. |
| Node `exportId`, `transitionParam` | Authored node ID and state-transition parameter; missing properties remain null. These are not save-plot indices. |
| Entry `replyEdges` | Preserves each edge's `index`, `category` and numeric `paraphrase` string reference. Existing `replies` adjacency is unchanged. |
| Conversation `matineeSequence` | Exact package-local sequence reference `{path,uIndex}`. |
| New `interrupt` record | Exact track export, containing `interpData`, `group`, `sequence` references and matching `conversations` found through their actual `MatineeSequence` property. |
| Interrupt `keys` | Original paired-array index, `timeSeconds` and `showInterrupt`. Floats retain roundtrip precision. Missing/misaligned/nonfinite data emits warnings and null values rather than inferred bounds. |
| Cinematic/matinee `data` | Actual `InterpData` references reached through the interpolation action's `Data` variable link. |

Join within the same package hash: `interrupt.interpData` to a cinematic's `matinees[].data[]`, then `cinematic.props.m_nNodeID` to `conversation.nodes[]` or `replyNodes[]` `exportId`. Confirm that the conversation also appears in `interrupt.conversations`. This associates the authored track with a concrete dialogue node rather than guessing from an object name. The existing cinematic traversal follows at most four downstream action edges; a missing join remains unresolved, never inferred. A `uIndex` can identify an import (negative) or export (positive); do not assume every reference is an export.

`--sequence` additionally includes exact `Node_Data_Sequence` path components for LE2, so conversation interpolation sequences are visible. LE1's level-sequence filtering remains unchanged. LE2 `--class-dump` prints numeric string-reference values and roundtrip float precision. Its generic body deduplication remains; use exact package/language filters when collecting evidence.

## LE2 state-event inspection

`--state-events` requires an explicit nonempty `--only` package-name substring for LE2. It enumerates every `BioStateEventMap` export in matching **top-level** `.pcc` files in the supplied directory, using LegendaryExplorerCore's existing binary converter. It does not apply the LE1 filename heuristic, assume an export index, recursively search DLC, or choose mounted-file precedence. Resolve effective packages before invoking it; [Zanethu source findings](../../research/le2-galaxy-fixture-source.md) explain why this matters.

Unlike LE1's unchanged text output, LE2 emits a JSON report containing `requestedIds`, inspected `packages`, matching `events`, `missingIds`, `duplicateIds`, `errors` and `scopedInspectionComplete`. Each event records the actual package path/hash, map path/export index and concrete element types with their complete serialized fields, including nested element data. It does not reduce an element to a guessed single boolean operation. Duplicate event IDs retain all matches for caller review; no override is selected. `scope.mountedCompleteness` is always false.

Missing IDs, no matching packages, package-game mismatches, parse failures or conversion errors produce a report with `scopedInspectionComplete: false` and exit `1`; invalid IDs or missing `--only` return `2`. Valid IDs are comma-separated nonnegative integers. Exit `0` means all requested IDs were read successfully **within the stated package scope**, not that every mounted dependency or resulting gameplay effect is known. Direct serialized element inspection cannot establish transitive script/journal effects, ordinary progression or runtime acceptance.

The installed base English `Startup_INT.pcc` was checked through this mode. It identifies event 4551 in `PlotManagerAuto.StateTransitionMap` with exactly two boolean elements: 4419 and 5679 become true, both with parameter substitution disabled. No direct 5678 mutation appears in that event. The test also requests an absent ID to verify that a partial match fails, and compares the unchanged LE1 text mode to the previous scanner on existing LE1 events. Synthetic invalid-package and empty-scope tests ensure errors cannot be mistaken for successful lookup. No plot recipe is created by these checks.

## Verified scope and remaining gaps

The installed English mechanic package produced 90 records, including one conversation, one interrupt, 39 cinematic events and 49 matinees. Every entry retained a nonzero text reference; a Renegade interrupt reply edge was present. The visibility track linked through its interpolation data and cinematic event to an authored node. Its two stored times were approximately 5.429 and 7.4299107 seconds. The ProCer reload sequence exposed both a tutorial-reload event and a save action. These are authored-data observations, not native timing, reachability, save validity or controller acceptance.

LE1 default/explicit scans of the installed captain scene produced the same 10 records and were byte-identical to the previous scanner output. The existing synthetic conversation-sweep suite also passed. This is targeted regression evidence, not exhaustive LE1 catalog equivalence.

Still outside this bounded change:

- External LE2 TLK resolution, localization/DLC mount ordering, duplicate-package precedence and Wwise audio extraction. `--wheels` and `--vo-extract` reject LE2 rather than applying LE1 assumptions.
- Automatic mounted LE2 state-map resolution, transitive dependency analysis and coherent plot recipe reconstruction. The new state-event mode requires a supplied directory and package selector; integrating all applicable language/DLC maps remains separate work. The old LE1-oriented `--references` search still rejects LE2.
- Complete conversation execution semantics. Default/custom interrupt windows, skip behavior, late/early acceptance and selected outcome require runtime observation. A visibility track alone is not a legal-input-window guarantee.
- LE2 launch/replay support in the existing LE1 automation. Use the protected LE2 session workflow and ordinary progression. Do not invoke native completion functions to claim actual VR input success.

The JSONL scan covers one supplied package directory and its existing language/file filters; it is not a mounted-game catalog resolver. Keep separate, hashed outputs for base and DLC packages until mount precedence is implemented. Never commit raw scan, decompiler or sequence output.
