---
name: crash-triage
description: Triages a game that crashed, hung, vanished or sat on a loading screen, on ME1, ME2 or ME3 - collects the evidence in order (the crash breadcrumbs, the first-chance and exit reports, the mod's and Halcyon's logs, Windows' Application log and minidumps, game-watch's evidence folder), reads the breadcrumbs (exception, native stack, script frames, the last ProcessEvents, handlers and writes), resolves our own frames to symbols with the matching PDB, sorts the fault into the known classes (script off the game thread, a kept pointer to a freed or reused object, a fault inside a render-thread hook, the quit-time lock) and records it in the OKF gotchas bundle. Use when a run or the owner's session ended in a crash report, an APPCRASH, a game that just disappeared, a frozen game with no report, or a load that never finished, and before changing code to fix one.
---

# After a crash, a hang or a load that never ended (all three games)

Collect first, theorise second. **A symptom that sounds familiar: read `docs/knowledge/gotchas/index.md` before
investigating** (the owner's rule); most crashes here have bitten before under another wording.

## 1. Which kind it was

| what you saw | what it usually is | first evidence |
|---|---|---|
| crash dialog / "The game crashed last session" | an unhandled exception | `crash-breadcrumbs.txt` |
| the game just vanished, no report | the game ended a fault its own way, past the filter | `crash-firstchance.txt`, the Application log |
| crash within ms of `game exiting` | quit-time fault | `crash-exit.txt` |
| frozen picture, no crash, no new log lines | a fault in a render-thread hook, the game thread waiting forever | first-chance lines in the mod's log |
| loading picture for minutes, console still answers | a stuck load | `tools/game-watch.ps1` evidence |

Never judge a load by console answers (gotchas/console-answers-during-a-stuck-load): ask `tools/game-watch.ps1` (one
verdict; exit 0 drawn, 1 loading, 2 stuck, 4 no game) or `tools/game-watch.ps1 -UntilWorld -TimeoutS 120` after any
action that can load. On a failure it saves `%LOCALAPPDATA%\MEVR\game-watch\<stamp>-<game>-<state>\` (testloop.status,
the mod's and Halcyon's log tails, crash reports newer than the watch, eye snapshots while the game thread answers);
the last failure is `%LOCALAPPDATA%\MEVR\game-watch.alert`.

## 2. The evidence, in this order

Copy it into the session folder or the scratchpad before anything relaunches the game (each file keeps one `.prev`).

1. `%LOCALAPPDATA%\MEVR\crash-breadcrumbs.txt` (`.prev.txt` the one before; also at the end of the mod's log): the
   unhandled-exception report, written once per process. Handled AVs never write it.
2. `%LOCALAPPDATA%\MEVR\crash-firstchance.txt` (`.prev.txt`): the same report when the game's own code reads or writes
   a null-ish address, the first time at that address, at most 3 a process. The "vanished" case.
3. `%LOCALAPPDATA%\MEVR\crash-exit.txt`: a fault after `crash::NoteProcessExit` (no crash offer, no APPCRASH).
4. The mod's log: `<Win64>\Logs\LE1MEVR.log` (`LE2MEVR.log`, `LE3MEVR.log`); the lines just before the end, any
   `first-chance access violation ...`, `process event: off the game thread: ...`, `reflect: field X.Y refused on ...`.
5. Halcyon's log: `%LOCALAPPDATA%\MELEVR\MELEVR_Log.txt`, `%LOCALAPPDATA%\MELE2VR\MELE2VR_Log.txt`,
   `%LOCALAPPDATA%\MELE3VR\MELE3VR_Log.txt` (its `[CRASH] code=... rva=...` line).
6. Windows: the Application log's APPCRASH (`Get-WinEvent -FilterHashtable @{LogName='Application'; Id=1000}
   -MaxEvents 5`: faulting module and offset) and WER's dump in `%LOCALAPPDATA%\CrashDumps\MassEffect<n>.exe.<pid>.dmp`:
   `python -I tools/minidump_scan.py <file.dmp> [--depth N]` (exception, faulting module+offset, a stack scan for
   return addresses: "probably on the stack", not a backtrace; a default dump has no heap, so no names).
   **The owner's machine keeps full dumps of the three games since 2026-12-08** (the owner's yes, after ME2's heap corruption,
   `0xC0000374`, research/78): WER LocalDumps per exe (`HKLM\...\Windows Error Reporting\LocalDumps\MassEffect<n>.exe`,
   DumpType 2, DumpCount 2, the same folder; ~10 GB each). Such a dump has the heap: the corrupted block and the one before
   it name the writer. Reading it needs WinDbg or cdb, not installed yet (installing is a download: ask first). Copy a full
   dump out of the folder before the game crashes twice more, since WER keeps only the newest two.
   A process-memory snapshot works on any dump: ProcessVmCountersStream (stream 22) has private commit, its peak and the
   working set.
7. The judge over the logs: `python tools/session-judge.py --mod <log> --halcyon <Halcyon log> --crash-dir
   %LOCALAPPDATA%\MEVR` (the known bad signs, with times).
8. A sequel run's earlier launches: the game truncates its logs at every start, so `tools/le2-halcyon-run` keeps each
   launch's mod log, renderer log and crash reports in `<session>\logs\launch-<request, UTC yyyyMMdd-HHmmss>\` (named
   `<folder>-<file>`: `Logs-LE2MEVR.log`, `MEVR-LE2MEVR.log`, `MELE2VR-MELE2VR_Log.txt`, `MEVR-crash-breadcrumbs.txt`; the last
   launch's also in `<session>\logs\` as before). Read the launch the crash belongs to, not the next one's.

## 3. Reading the breadcrumbs (research/36 "Reading it")

- **The exception line**: code, module+offset, AV target, faulting thread and the game thread. Same thread as the game
  thread or not is the first fork. In the exe: `tools/ghidra/decompile.ps1 exe+0x...` (one Ghidra process at a time).
- **The native stack** (unwound from the fault). Frames in `LE<n>MEVR.asi` / `LE<n>MEVR_mod*.dll` are ours: resolve them
  against **the exact binary and PDB that crashed**, never whatever is installed now (a deploy overwrites them):
  `python tools/resolve-native-symbols.py <copy of the ASI or mod DLL> <rva> [<rva> ...]` (llvm-symbolizer from the VS
  Build Tools, or `--symbolizer`). Release PDBs are in `dist\MEVR-<version>-symbols`.
- **A hot-reloaded mod's frames** (development builds; since lane BETA4, 2026-11-27): the module column reads
  `LE<n>MEVR_mod.<launch YYYYMMDD-HHMMSS>.g<N>.dll+0x...`, and that generation is kept in its own folder,
  `%LOCALAPPDATA%\MEVR\shadow\LE<n>MEVR_mod.<launch>.g<N>\`, with its image, its PDB under the name the image records
  (`LE<n>MEVR_mod.pdb`) and `generation.txt` (source, launch, process, the PDB's GUID and age, `key`). Resolve with
  `python tools/resolve-native-symbols.py %LOCALAPPDATA%\MEVR\shadow\<module without .dll>\<module> <rva>` (llvm-symbolizer
  takes the PDB beside the image). The host keeps the newest 3 generations per game and every one a crash report
  (`crash-breadcrumbs`, `crash-firstchance`, `crash-exit`, each with its `.prev`) names; copy the folder into the session
  before more reloads or launches if you need it later. The mod log says `hot reload: generation N kept in <folder> with its
  PDB ...` (or why not). A module named `LE<n>MEVR_mod.<N>.dll` is an older host's: its PDB was never kept.
- **The script frames**: innermost first, function, object, bytecode offset (decompile the function in Legendary
  Explorer for the statement). LE1 names everything; LE2 and LE3 print pointers only.
- **ProcessEvent ring**: the last entries, especially one still IN ENGINE on the faulting thread; an entry on another
  thread near the crash is a red flag.
- **Handlers and writes**: the mod's CallFunction handlers IN MOD, and our `write_journal` writes in the last few ms
  (tag, address, first 8 bytes). A write right before a fault at a nearby address names the culprit.

## 4. The known classes (each has a gotcha; read it, not just this line)

- **Script off the game thread** (process-event-off-the-game-thread): ProcessEvent from Present/render races the VM's
  globals (GPropAddr...); e.g. `memset` in `TArray::AddZeroed` under `execLet`. Look for `process event: off the game
  thread:`; fix through `MevrBridge::QueueProcessEvent` / `plugin/GameThreadCalls`.
- **A kept pointer to a freed or reused object** (kept-pointer-another-object, stale-class-index): `IsAlive` says yes
  for another object at the same address after a load; crashes in the engine's purge on a reload. Keep it as a
  `ue3::Kept`, write only through `Live()`; walk pawns with `LivePawns`.
- **A fault inside a render-thread hook** (render-thread-fault-hangs-the-game): the engine's handler ends the render
  thread, the game thread waits forever; no report, only first-chance lines. Read renderer views inside the render,
  wrap render-thread work in SEH.
- **Quit-time** (quit-time-fault-in-a-deleted-lock): AV at `ntdll.dll+0x1A12D` writing 0x24 right after `game
  exiting`: something waited in the ExitProcess hook. Nothing may wait there.
- Also: reply natives without a standing wheel (conversation-reply-natives-without-a-wheel), `scale set` during a
  load on the sequels (me2-scale-set-during-load), LExSDKv2 wrappers (lexsdk-function-wrappers).

## 5. Record it

- **It bit before**: add today's date to the gotcha's `bitten` (dates are added, never replaced), the new wording to
  its symptom table, what was learned to its cause, a line to `docs/knowledge/log.md`; update its index line.
- **New, and it cost hours or will come back**: follow `docs/knowledge/how-to-write.md`: a file
  `docs/knowledge/gotchas/<mechanism>.md` (named for the mechanism, not the symptom), frontmatter `type: Gotcha`,
  `title`, `description`, `tags`, `status`, `timestamp`, `generated`, `bitten`; sections Symptom, Cause, Check, Fix in
  place, Citations; a line in `gotchas/index.md` and in `log.md`. Then `python tools/check-okf.py docs/knowledge`
  (ctest `mevr-okf`).
- Put the finding with its sources in the feature's research note; mark guesses **[verify]**.
