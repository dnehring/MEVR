<!-- SPDX-License-Identifier: MIT -->
# Engine access

How the mod reaches the engine: script hooks, the reflection layer, native code. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Script-level hooks wait for the script packages

- Script-level hooks must wait for the script packages to load (they aren't there at attach).
  `Mod.cpp` retries every second before installing the ProcessEvent hook (LE1: `ue3::runtime::Init`, then
  `Engine.Camera.UpdateCamera` through our reflection layer, research/34 stage 3; LE2 the same since 2026-11-14, M1:
  ME2's layout in `engine/GameAdapter.hpp`, research/le2-engine-access-discovery.md "M1: what ME2's code showed"; LE3 the
  same since L3-1; **no game falls back to LExSDKv2 since 2026-11-16**, T04, research/34 section 6.4: with the layer off
  the game features stand down, and `engine/Legacy` is the LE2 diagnostic host's only).
  Engine reads go through `src/ue3/` (handles, `Params`); LExSDKv2 use belongs only in ReflectCheck's reference side
  and the LE2 diagnostic host (`MEVR_LE2_DIAGNOSTIC`), never in a module a players' build compiles (the hooks and RVAs are ours since stage 4: `core/Hook`'s
  `hook::Context`, every raw address in `engine/Addresses.hpp`, research/34).

## The reflection layer and kept pointers

- **New engine access goes through our reflection layer `src/ue3/`** (research/34): `ue3::ClassRef`,
  `FieldRef`, `FunctionRef`, `ue3::Params` + `ue3::runtime::Call`. LExSDKv2 is being removed (licence);
  don't add new uses of it. The mod's start logs `reflect: N of M checks agree` and writes
  `%LOCALAPPDATA%\MEVR\reflect-check.json` (our layer against LExSDKv2, while both exist).
  Since stage 2 no `src/game` file includes LExSDKv2: the player's shared handles are in `game/Player`,
  hook blocks are read through parameter handles (`FieldRef{functionRef, "ReturnValue"}`), engine
  strings through `ue3::memory` (`OwnedString`, `FreeString`), and every game's all-game reads through `ue3` (LE2's
  since 2026-11-14, LE3's since 2026-11-16; a module comes to a sequel by `Ready()` to `Up()` and
  `ue3::kEveryGame` handles, research/le2-engine-access-discovery.md). Every class, field, function or parameter you resolve
  needs a row in `engine/ReflectCheck`; a failed lookup stands the feature down with a log line. `IsAlive` is safe on a
  pointer whose memory the engine gave back (a guarded read of the header, 2026-11-10: a hot reload eight levels after the
  flow module kept its conversations ended the game); a kept object pointer is still checked with it before every use. **But
  IsAlive says yes for another object at the same address** (a load frees the object, the engine reuses its memory and GObjects
  slot): an object you will write later is kept as a `ue3::Kept` and written only through `Live()` (alive and still the same slot,
  class and name), and a `FieldRef` refuses a class's field on an object of another class (`reflect: field X.Y refused on ...`,
  once per field); CameraShake's put-back into such an object crashed ME2's third same-map reload (2026-11-19,
  research/le2-reload-crash.md, gotchas/kept-pointer-another-object). A level torn down under a scene (a save's load) leaves
  freed pawns in the world's pawn list whose `NextPawn` is garbage: walk it with `LivePawns` (game/ConversationWorld), which
  stops at the first dead entry (a record's bystander list read 0xFFFFFFFFFFFFFFFF there and ended the game, 2026-11-12).

## The encrypted .text; Ghidra

- The exe's `.text` is encrypted on disk (EA DRM). Check RVAs statically with
  `tools/verify_rvas.py` (`.pdata` function bounds); byte checks only work in-process. The host
  saves the decrypted `.text` once per exe build to `%LOCALAPPDATA%\MEVR\dump`, at attach before
  any hook patches it (the `.txt` lists starts other ASIs already patched);
  `local-tools/splice_text.py` (gitignored, never published: it rebuilds a decrypted copy of the exe) turns it into
  a disassemblable copy.
  Local research data: never commit or share dumps or spliced exes.
- **Read native code with Ghidra, not dumpbin:** `tools/ghidra/decompile.ps1 0xC621E0` (RVA,
  `exe+0x...` or a name; `-Search`, `-Rename`/`-Comment -Record`) prints C, callers, callees and
  vtable slots. Setup and the MCP server: [tools/ghidra/README.md](../../tools/ghidra/README.md). One
  process at a time on the project: each session's MCP server opens it at its first call and closes it after 10 idle
  minutes (`tools/ghidra/mcp_server.py`, since 2026-11-26), so a "locked" answer means another session or decompile.ps1
  has it now; the next call tries again (gotchas/ghidra-project-held-by-an-idle-session).
