---
name: native-code
description: Reads the game's native (C++) code and adds a raw exe address or hook safely - decides first whether the reflection layer (src/ue3 FunctionRef/FieldRef, engine/ReflectCheck rows) already reaches it, else finds the function in Ghidra (tools/ghidra/decompile.ps1 or the GhidraMCP tools), checks its bounds against .pdata (tools/verify_rvas.py), finds callers and string references (tools/xref.py), makes a unique byte pattern from the decrypted .text dump (tools/rva-patterns.py), lists it in src/engine/Addresses.hpp so the exe gate checks it at attach, and passes ctest mevr-rva-table - while keeping dumps, spliced exes and decompiled code off the public repository. Use when a feature needs a native function, global or vtable slot no UnrealScript route reaches, when a hook or `k...Rva` constant is added or moved, when a log says an address moved, or before writing research notes about native code.
---

# Native code: reading it, and adding an address

All RVAs target **2.0.0.48602** (all three exes; `notes/game-inventory.md`). The host fails closed on any other version, and
unless every address in `src/engine/Addresses.hpp` is where its table says (`core/Exe`: .pdata bounds and byte patterns; the log
names each one that moved).

## First: does it need a raw address at all?

Prefer the reflection layer `src/ue3/` (research/34): `ue3::ClassRef`, `FieldRef`, `FunctionRef`, `ue3::Params` +
`ue3::runtime::Call`, run on the game thread. Every class, field, function or parameter resolved needs a row in
`engine/ReflectCheck`; a failed lookup stands the feature down with a log line. A raw RVA only for what script can't reach: a
native body to pre/post-hook (`engine/SelectionGaze` on UpdateSelection, `engine/BodyBounds` on UpdateBounds), an engine global,
a render-thread function, a vtable slot.

- `ue3::runtime::Call`, not raw ProcessEvent: ProcessEvent skips a native with an opcode of its own (`iNative` != 0: `Trace`,
  `Destroy`, `SetLocation`...) unless the index is cleared for the call (gotchas/process-event-skips-opcode-natives).
- Never call LExSDKv2's generated function wrappers: all 5,301 LE1 native wrappers do `FunctionFlags |= ~0x400`, setting every
  flag on that UFunction for good. No new LExSDKv2 use at all; it never goes in a path a players' build compiles
  (`MEVR_LE{1,2,3}_LESDK=OFF`; only ReflectCheck's reference side and the LE2 diagnostic host).
- Never call ProcessEvent (anything running UnrealScript) off the game thread.

## Reading native code (Ghidra)

The exe's `.text` is encrypted on disk (EA DRM). The host saves the decrypted `.text` once per exe build at attach to
`%LOCALAPPDATA%\MEVR\dump\MassEffect-<timestamp>.text.bin` (+ `.txt` with `text_rva` and starts other ASIs patched).
`tools/ghidra/setup.ps1` splices it into a disassemblable exe (maintainer-local `local-tools/splice_text.py`, never published)
and builds the project (once per build, ~8-11 min; run it in the background). Setup: `tools/ghidra/README.md`.

```powershell
tools\ghidra\decompile.ps1 0xC621E0                 # RVA; also exe+0x..., 0x140..., or a name
tools\ghidra\decompile.ps1 -Search MuzzleLoc        # functions and labels by name
tools\ghidra\decompile.ps1 -Game LE2 0x...          # LE2/LE3 projects
tools\ghidra\decompile.ps1 0xC589F0 -Rename ABioWeaponRanged::TraceShot_guess -Record   # -Record: symbols-le1.csv
tools\ghidra\decompile.ps1 0xC589F0 -Comment "end = start + aim * GetTraceRange" -Record
```

The header lists callers, callees and data pointers (vtable slots: virtuals have no direct callers; an `exec` thunk calls the
C++ virtual through a slot). A WARNING means the dump's prologue is a hook jmp. Names come from the natives dump (`[Debug]
dumpNatives = 1` or `MEVR_DUMP_NATIVES=1`), LExSDKv2's RVA table and `tools/ghidra/symbols-le1.csv`; mark guesses `_guess`.

**One process at a time on the project**: `decompile.ps1`, `setup.ps1`, `seed.ps1` and the GhidraMCP server (`mcp.ps1`, tools
`mcp__ghidra__*`: `decompile_function_by_address` takes absolute `0x140...`, `search_functions_by_name`, `get_xrefs_to`,
renames) each open it. A session's MCP server opens it at its first call and closes it after 10 minutes without one
(`tools/ghidra/mcp_server.py`), so a "locked" answer from either means another session or script has it now: try again
later; a server started before 2026-11-26 holds it until its session ends (gotcha ghidra-project-held-by-an-idle-session
says how to free it). Call `get_program_info` first in MCP.

Cross-references on the spliced copy (byte scan; "0 references" is strong evidence, not proof):

```powershell
python -I tools\xref.py <spliced exe> --rva 0x4C5300            # calls, jumps, loads of an RVA
python -I tools\xref.py <spliced exe> --string "SkelControlLimb"
python -I tools\xref.py <spliced exe> --natives --filter Bone    # execName -> RVA; spot-check one first
```

Our own binaries' RVAs (a crash stack in LE1MEVR.asi): `python -I tools\resolve-native-symbols.py build\Release\LE1MEVR.asi 0x1234`.

## Adding a raw address, step by step

1. Find it in Ghidra; record the name (`-Rename ... -Record`).
2. Check bounds statically (.pdata is plain on the shipped exe): a function start, or inside which function:
   `python -I tools\verify_rvas.py "<game>\Binaries\Win64\MassEffect1.exe" UpdateSelection=0xC79D70`
3. Make a pattern from the dump, unique in `.text`, rel32 and RIP displacements wildcarded:
   `python -I tools\rva-patterns.py %LOCALAPPDATA%\MEVR\dump\MassEffect-<ts>.text.bin --exe <exe> Name=0xC79D70:function`
   Kinds: `function` (first bytes), `code` (an address inside a function), `end`, `data` / `data+N` (a global through a
   RIP-relative instruction; N = immediate bytes after the displacement, the entry's `tail`).
4. Add it to `src/engine/Addresses.hpp` in the game's namespace (`le1`/`le2`/`le3`): an `inline constexpr std::uint32_t
   kName = 0x...;` with a comment (what it is, which module, the research note), and a `kTable` entry with the printed
   pattern, offset, site and user. A `constexpr ... k<Name>Rva = 0x...;` next to its use elsewhere in `src/` must also be in
   the table (per-game addresses sit next to their use, e.g. `engine/SceneView.cpp`, but are listed here).
5. Hook through `core/Hook`'s `hook::Context`; never uninstall a hook another hooker may sit on. Wrap render-thread work in
   SEH. Every new write into engine memory gets `write_journal::Wrote("Module.what", address, size)` right after it.
6. Check: `ctest -C Release --test-dir build -R mevr-rva-table` (fails on a `k...Rva` constant missing from the table), and
   `mevr-tests`, which checks the patterns against the dump when it's on the machine. Build `build-trilogy` and `build-mono`.
   In the game, the attach log must not name the address as moved.

## What stays local (public repository)

- Dumps (`%LOCALAPPDATA%\MEVR\dump`), spliced exes, the Ghidra project, its logs and decompile output
  (`%LOCALAPPDATA%\MEVR\ghidra`): never commit, share or copy into the repo tree.
- No decompiled or near-whole reconstructed game code in notes, research or comments: write facts (addresses, offsets,
  field meanings, call order) in our own words. Printed patterns and our names (`symbols-le1.csv`) are ours to commit.
- Unverified UE3 assumptions are marked **[verify]** in `research/` and the hypothesis table `research/08-ue3-hypotheses.md`.
