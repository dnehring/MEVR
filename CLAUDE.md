# ME VR Attempt

Native VR mod for Mass Effect Legendary Edition (BioWare's UE3 fork): a C++ ASI plugin loaded by
our own `bink2w64.dll` loader (`src/loader`) or ME3Tweaks' LEBinkProxy, on top of LExSDKv2. One VR system for LE1/LE2/LE3, built LE1 first. Game
mechanics may change to fit VR (see `docs/trilogy-design.md`).

**ME2 continues ME1** (the owner, 2026-11-14): [the continuation plan](docs/le2-continuation-plan.md) (milestones M1-M7:
engine access, the host's services, VRIK fast-tracked, the menus, the cinema screen, the rest, shipping) is ME2's
record (the work list is docs/trilogy-plan.md since 2026-11-16); ME1's systems and defaults on ME2, deviating only where the game forces it. Its lanes run as parallel sessions;
ME2 ships after M5; interrupts on the triggers; the Hammerhead with the Mako's controls and cockpit. **One game run at a
time across sessions:** `tools/le2-halcyon-run/run-lock.ps1` (its `prep.ps1`/`restore.ps1` for ME2 runs on the fake headset).
**One trilogy, one ledger** (the owner, 2026-11-16: unify the approaches; work that ignored ME1's prior art was wasted):
[docs/trilogy-parity-ledger.md](docs/trilogy-parity-ledger.md) rates every ME1 system on ME2 and ME3 (shared, adapted,
forked, missing, n/a; verified or not) with its code and the check that moves it; `tools/parity-ledger.py --write`
regenerates its facts, and ctest `mevr-parity-ledger` fails after a change to a host list, a service, a module's gate or
a seam until they are regenerated and the rows reread. Read a system's row before porting it to a sequel; build it as
the shared core plus a per-game adapter, never as another game-specific copy (a "fork" in the ledger).
**Sequel work starts at [the trilogy plan](docs/trilogy-plan.md)** (2026-11-16): the one work list, keyed by feature
(T01-T53), with the owner's rules gathered once, each feature's shared module, what is left per game, the check that
closes it, who has it, the order, shipping per game and the open owner questions; states and evidence are the ledger's.
The per-game plans named in the paragraphs around this one stay as records and no longer list the work. Take a feature
for every game at once, and update its entry and the ledger in the landing that moves it.

**LE3 port entry point:** [ME3 implementation plan](docs/le3-port-implementation-plan.md),
[current reuse audit](docs/le3-port-reuse-audit.md) and [melee audit](research/le3-melee-audit.md) define the next port.
Keep one shared implementation with three native adapters; audit existing ME1/ME2 systems before adding code.
The plan's implementation ledger tracks foundation work separately from native acceptance. First-person world conversations are
release scope on ME2 and ME3 since 2026-11-19 (the owner changed priorities; one module, `game/SequelConversationWorld`, on ME1's
rules; experimental and off by default, the 3D cinema screen the default: docs/trilogy-plan.md T49);
authored seated scenes (such as shuttles) must reject traversal while retaining head tracking.
**In first person, Shepard's authored animation never plays on the body the player sees and is** (the owner's general rule,
2026-11-20: the player's tracked body is what his body does; where the game depends on an animation, keep its logic, not its
motion). [research/76](research/76-no-authored-shepard.md) is the audit of where it still plays and the plan (T55); scripted
hand actions become the player's through scene actions (research/75, T54).

## Git

- **Commit freely.** The user gave standing permission (2026-10-07) to commit without asking.
  Commit at natural checkpoints (milestones, verified changes).
- **Public repository:** `origin` is https://github.com/dnehring/MEVR (public since 2026-10-23). **The user
  pushes**; prepare a push by checking what `origin/main..main` adds: commit emails only the no-reply address
  (`17148851+dnehring@users.noreply.github.com`, set in this repo's config), no game data, dumps, recordings,
  snapshots or binaries, no personal paths, no decompiled or near-whole reconstructed game code in notes, every
  file with its SPDX line (`tools/check-spdx.py`). Push only `main`: never the local `backup/pre-rewrite-main`
  or `worktree-agent-*` branches. `notes/publication-audit.md` stays local.

## Licensing rules (GPL-3.0 project since 2026-10-08)

- The project as a whole is GPL-3.0 (`LICENSE`, `NOTICE.md`); our original files are MIT
  (`LICENSES/MIT.txt`, README "Licensing"). Code from GPL-3.0-compatible sources may be
  copied and modified: GPL-3.0 (Halcyon's MassEffect1/2/3-VR, Overlord, h2-mod, Legendary
  Explorer) and permissive (REFramework, vrframework, MinHook, ImGui). Keep their copyright and
  license notices, and list them in `NOTICE.md`. GPL-2.0-only code is **not** compatible.
- **SPDX line on every new file** (first line, its comment syntax): `SPDX-License-Identifier: MIT`
  for our own code, `GPL-3.0-only` for anything in `src/halcyon/` or containing code adapted from a
  GPL source (and then list it in `NOTICE.md`). Copying GPL code into an MIT file makes it GPL: change
  its line. `python tools/check-spdx.py` lists files without one (`--add MIT <files>` adds it).
- Halcyon's code lives in `src/halcyon/`: imported verbatim in its own commit, then modified, so
  `git log` shows exactly what we changed.
- Closed binaries (e.g. the ME2VR download): never disassemble, decompile or run them. Their
  READMEs, configs and log strings are fair game for concepts.
- UEVR and TF2VR are all rights reserved: never clone or copy.
- LExASIs and LEBinkProxy have no license: read for patterns; ask ME3Tweaks before copying.
- LExSDKv2: use as a git submodule only, never vendored into `src/`.

## The renderers and the host

- **Direction (user, 2026-10-08): our work is VRIK** (controller aim, arm IK, the gun in the hand,
  two-handed grip, the reticle along the gun). Halcyon's experience is the core: touch it as little
  as possible, only to fix its bugs (like the HDR blue screen) or where VRIK needs a seam. Before
  changing one of its settings or behaviours, compare with upstream (`reference/MassEffect1-VR/
  release/`, `vr_config.h` defaults). **No head aim:** the deploy writes `combatHeadAim = 0` and
  `makoHeadAim = 0`; the hand aims, the head drives the view only (one exception, ours, not Halcyon's: the Mako's turret
  riding in the cockpit, docs/systems/mako.md).
- **Each game's VR renderer is Halcyon's, inside our host** (LE1 since 2026-10-08, LE2 since 2026-11-14, LE3's candidate
  host: research/le3-renderer-integration.md): `src/halcyon/le1`, `le2`, `le3`, static libraries linked into the **host**
  ASI, so not hot-reloaded. It owns OpenXR, Present, stereo, first person and head look. Its logs are
  `%LOCALAPPDATA%\MELEVR\MELEVR_Log.txt` (LE1) and `MELE2VR_Log.txt`; its settings `MELEVR.ini` in `Binaries\Win64\ASI` (LE1),
  `MELE2VR.ini` and `MELE3VR.ini` next to the game's exe. Each tree pins one supported configuration after every ini load
  (`MevrBridge::ModernBaseline` on LE1, `ApplyMevrBaseline` on LE2 and LE3): life-size stereo, first person with the head
  hidden, no head aim, no stick pitch, flat menus, conversations and cutscenes on the 3D cinema screen. Its keys, menus,
  each game's host renderer and ME2's HDR swap chain and HUD panel: [docs/systems/renderer.md](docs/systems/renderer.md).
- **The player's menu is ours** (RmlUi 6.3 in the host; both sticks held, or `\`):
  [docs/systems/main-menu.md](docs/systems/main-menu.md). Halcyon's own menu (Ctrl or Shift + `\`) is the developer fallback.
- Motion controllers reach the game as Xbox pad 0 (`game/GamepadBridge`, mapping `game/GamepadMapping`, bindings ours in
  `core/xr/Input`); nothing depends on a menu or system button (docs/systems/input-and-movement.md).
- **One seam vocabulary for the three renderers** (2026-11-16, research/trilogy-seams.md): a seam more than one renderer
  has is `MevrSeams::X` in `src/halcyon/MevrSeams.h` (one signature; implemented once in `plugin/Seams.cpp` where every game
  answers alike, else in that game's bridge); each tree's `mevr_bridge.h` holds only its own. A shared host module asks
  `renderer::Capabilities()` (`plugin/Renderer.hpp`) instead of `#if MEVR_WITH_HALCYON_LEx`.
- Our seams into it are marked `[MEVR]`; LE1's own are declared in `src/halcyon/le1/mevr_bridge.h`
  (implemented in `src/plugin/HalcyonBridge.cpp`): static OpenXR loader, our controller actions
  on its session, Touch → Xbox pad 0 in its XInput hooks. Keep changes to its files small and
  marked; `git log -p -- src/halcyon` must show every change.
- The mod learns from `HostServices::controllers` that the host owns VR, and then skips our own
  VR output (`core/vr/Output`), scene view hook, reflection fix, XInput hook and VR hotkeys.
- **UObject::ProcessEvent is hooked by the host at attach and never removed** (all games); the
  mod's handlers run through `HostServices::setProcessEventCallback`. Halcyon hooks it too, with
  its own MinHook, on top of ours: never uninstall a hook another hooker may sit on.
- **Never call ProcessEvent (or anything that runs UnrealScript) off the game thread** (the engine tick's).
  The script VM keeps its state in process-wide globals (GPropAddr, GRuntimeUCFlags...), so a call from the
  Present/render thread races the game thread's script. That caused the 2026-10-23 crash (Halcyon's
  Present-thread hides; [research/36](research/36-crash-breadcrumbs.md)). Halcyon's `ProcessEventSEH`
  (head_aim.cpp, game_camera.cpp) queues off-thread calls for the next tick (`[MEVR]` seam,
  `MevrBridge::QueueProcessEvent`, `plugin/GameThreadCalls`). The host hook logs any other call as
  `process event: off the game thread: <fn>`.
- **Crash breadcrumbs** (research/36, HostServices v18): the host keeps the last 128 ProcessEvents, the mod's
  CallFunction handlers and the mod's writes into engine memory. Every new write into engine memory gets a
  `write_journal::Wrote("Module.what", address, size)` right after it (`core/WriteJournal.hpp`).

## How we work

`docs/development-approach.md`: build on Halcyon and own the VRIK; let Claude see the game through
the test loop (eye snapshots, pose recording and replay); read the engine with Ghidra
(`tools/ghidra`, GhidraMCP) instead of by hand; parallel agents in worktrees (at most two at a time), merged only after
`build-trilogy` (it contains the LE1-only `build`) and `build-mono` build and the tests pass; inside a game run, iterate by hot
reload rather than relaunching, and show ME1 unchanged by its compiled code before running a same-pose pair (the owner,
2026-11-17: the process was much too slow).

**The agents' workflow tools** (2026-11-27, [research/93](research/93-agent-workflow.md), the skill `agent-workflow`; seven weeks of
transcripts measured): `tools/mevr-status.ps1 [-Has <commit>]` (the game, its world, each game's installed build and whether a
commit is in it, locks, crash files: one call, exit 0), `tools/mevr-log.ps1 -Game LEn [-Tag x] [-Errors]` (what the logs said
since your last look), `tools/build.ps1 -Tree <tree> [-Check] [-Test]` (one build per tree, a `RESULT` line, the real exit code;
never pipe a build through grep), `tools/worktree-init.ps1` (a fresh worktree's submodules: never copy them),
`run-lock.ps1 -Take -Wait` in the background. Wait for background work by its notification, never sleep-and-poll; edit with
Edit, not scripts. **Hooks** (`.claude/settings.json`, `tools/hooks/guard.py`, rows in `tools/hooks/rules.json`, ctest
`mevr-hook-guard`) refuse the commands that kept failing and add the known fix to familiar failures; when a gotcha bites again,
add its row.

## Before each VR milestone

Read the matching chapter of `reference/vrframework/guides/` (MIT, a 17-part guide on adding
VR to closed engines): 07 frame timing, 08 stereo, 09 camera math, 10 submission and TAA,
11 HUD, 12 input, 14 engine quirks. Don't re-derive what it already explains.
`research/12-vr-frameworks-survey.md` explains why we keep our own small core rather than
switching frameworks.

## Layout and workflow

- `research/`: sourced findings. Record new findings here with sources. Mark unverified UE3
  assumptions **[verify]** and update the hypothesis table in `research/08-ue3-hypotheses.md` as
  they're confirmed or refuted.
- `docs/`: plans and decisions. Keep them consistent with `research/`.
- `docs/knowledge/`: the knowledge bundle ([Open Knowledge Format](https://okf.md/spec/): markdown with YAML
  frontmatter, `type` the only required key). `gotchas/` holds every problem that bit twice or cost hours: the symptom
  in every wording it had, the cause, the fastest check, the fix in place, the dates it bit (`bitten`). **When a
  symptom sounds familiar, read `docs/knowledge/gotchas/index.md` before investigating; when one bites again, add the
  date and the new wording there.** New ones follow `docs/knowledge/how-to-write.md`; `python tools/check-okf.py
  docs/knowledge` (ctest `mevr-okf`) checks the bundle.
- **Every agent works from this file** (2026-12-11: Codex works here beside Claude sessions): [AGENTS.md](AGENTS.md) sends other
  agents here and maps Claude's tools to theirs. **The owner's decisions and the working rules live in the repository**, never
  only in one agent's private memory: [owner-decisions](docs/knowledge/owner-decisions/index.md) (product and design rules) and
  [working-rules](docs/knowledge/working-rules/index.md) (game runs, evidence, builds, deploys, the checkout). Read them before
  proposing a design; record a new decision there in the same commit (a memory may keep a pointer). Deploys while several
  agents work: `tools/deploy-claim.ps1`.
- **Paused work** (2026-11-30): [docs/knowledge/workstreams/paused-work.md](docs/knowledge/workstreams/paused-work.md) is the
  living start page for resuming any stream (one row each, its hand-over page under `paused/`). Resuming one: read its page
  first; landing a change to it: update its page and row in the same commit.
- `reference/`: read-only third-party clones (gitignored). Recreate with `tools/fetch-references.ps1`.
- `tools/motion/` (generated animation: NVIDIA ARDY text-to-motion retargeted onto ME skeletons), `tools/rig/` (re-rigged
  characters: hair chains and soft-tissue bones) and `tools/qa-combos/` (QA combinations on every game without a hand-made
  save; the skill `qa-combinations`): each README is the flow and its reference (this file's longer entries:
  [docs/systems/repo-tools.md](docs/systems/repo-tools.md)). A change to a flow goes into its README and self-test; their
  outputs (skeleton TSVs, built packages, generated saves) are game data and stay local.
- `notes/headset-checklist.md`: everything that still needs the user in the headset, by area and owning session, plus
  what Claude can check alone on the fake headset. Add a line when you build something that needs the headset; delete it
  (and write the result in its research note) once it's checked.
- `notes/game-inventory.md`: exe versions and hashes from `tools/inventory-game.ps1`. Re-run after
  game updates. All three exes are 2.0.0.48602 (the build LExSDKv2's RVAs target).
- `mods/`: raw mod downloads (gitignored). Unpack `.m3m` merge mods with `tools/extract-m3m.ps1`.
  MassFPS by Aphar (Nexus mod 1731, fully permissive) was studied locally
  ([research/11](research/11-massfps.md)); its files aren't in the repository: download it from Nexus
  and extract it with `tools/extract-m3m.ps1` to read them.
- Game install: Steam app 1328670, currently `C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition`.
- Dev machine: RTX 4090, Quest via the Oculus OpenXR runtime, VS 2022 Build Tools (no IDE), CMake.

## Build

- Configure: `cmake -S . -B build -G "Visual Studio 17 2022" -A x64`. Build:
  `cmake --build build --config Release --target MEVR-LE1`, producing `build/Release/LE1MEVR.asi`.
- **Build with `tools/build.ps1 -Tree <tree> [-Check] [-Test]`** (one build per tree at a time, Idle on the E-cores only while a
  game runs, errors only, a `RESULT` line, the real exit code). By hand while a game runs: `$env:CL_MPCount=8; cmd /c start "" /b
  /low /affinity FF0000 /wait cmake --build <dir> --config Release --parallel 2 -- -nodeReuse:false -p:EnforceProcessCountAcrossBuilds=false`
  (keep passing the last switch: a tree configured from an older commit still sets it, gotchas/msbuild-cross-build-semaphore).
  The parallel compiles and the prebuilt third-party cache (`%LOCALAPPDATA%\MEVR\build-cache`):
  [docs/systems/build.md](docs/systems/build.md).
- **A build of latest for the owner to play: `tools/play-latest.ps1`** (2026-11-26; `-Games`, `-Ref`, `-Tests`, `-NoInstall`):
  a warm, locked worktree (`.claude\worktrees\play-latest`, its `build-mono`) moved to main, only the install's targets
  built, `deploy-asi.ps1` per game (the replaced files to `%LOCALAPPDATA%\MEVR\play-backup`, newest 3), then
  `clean-worktrees.py --apply` removes finished worktrees. 16 s with nothing changed; never a fresh worktree for this.
- Deploy: `tools/deploy-asi.ps1 -Game LE1` (needs the ME3MM ASI loader). The log is at
  `<Win64>/Logs/LE1MEVR.log` or `%LOCALAPPDATA%/MEVR/`.
- **Hot reload (default build):** `LE1MEVR.asi` is a small host; the code lives in
  `LE1MEVR_mod.dll`, which the host reloads within about a second of each rebuild (the
  `.modpath` file points at `build/Release`). So during a play session, just rebuild
  `MEVR-LE1-mod`; the user stays in game. Changes to `src/plugin/` (the host) need the game
  closed and a redeploy. Each generation is kept with its PDB in `%LOCALAPPDATA%\MEVR\shadow\<GAME>MEVR_mod.<launch>.g<N>\`
  (the newest 3 per game and any a crash report names; the skill `crash-triage` resolves them). Release builds use `-DMEVR_HOT_RELOAD=OFF` (one ASI; e.g. `build-mono/`).
- Script-level hooks wait for the script packages to load (`Mod.cpp` retries every second). Engine reads go through
  `src/ue3/`; LExSDKv2 use belongs only in ReflectCheck's reference side and the LE2 diagnostic host, never in a module a
  players' build compiles; every raw address is in `engine/Addresses.hpp`
  ([docs/systems/engine-access.md](docs/systems/engine-access.md)).
- Trilogy check: `build-trilogy/` (configured with `-DMEVR_BUILD_LE2=ON -DMEVR_BUILD_LE3=ON`) must
  keep building all three games. Per-game field spellings go in `src/engine/GameAdapter.hpp`;
  per-game addresses sit next to their use (e.g. `engine/SceneView.cpp`).
- Offline tests: `cmake --build build --config Release --target mevr-tests`, then
  `ctest -C Release --test-dir build`. Put game-independent math there. A test's scratch files go under
  `mevr::tests::TempRoot()` (`tests/TestTemp.hpp`, `%TEMP%\mevr-tests-<pid>`), never a fixed name in `%TEMP%`: every
  worktree's tests share it.
- **The VR values of the game's own settings are the mod's to apply** (`game/SystemSettings`): BIOEngine.ini's
  `[SystemSettings]` wins over GamerSettings' and the game rewrites it, so the mod sets them with `scale set` again after
  every level change, each boolean through its opposite first; `tools/vr-game-settings.ps1` writes GamerSettings' and puts
  the player's back (`-Restore`) ([docs/systems/build.md](docs/systems/build.md), gotchas/system-settings-precedence).
- **Players' builds**: no LExSDKv2 on any game (`MEVR_LE1_LESDK`, `MEVR_LE2_LESDK`, `MEVR_LE3_LESDK` off;
  `package-release.ps1` refuses a tree that links it); the version is written once (`project(MEVR VERSION x.y.z)` in
  `CMakeLists.txt`); the owner's dev settings are the shipped defaults; MEVR Setup is tested only on a fake game
  ([docs/systems/installer-and-release.md](docs/systems/installer-and-release.md), the skill `release-prep`).
- The mod connects to Windows' active OpenXR runtime (Oculus, or SteamVR for Steam Link). The
  user currently uses Steam Link / SteamVR.
- The game's D3D11 device is SINGLETHREADED: no deferred contexts, and all D3D/XR work happens
  on the render thread inside the host's Present callback. Its backbuffer is FP16 (scRGB, linear).
- Quitting from the headset's menu (session EXITING) must turn VR off, not recreate the session.
  The host hooks ExitProcess so XR shuts down before the Oculus DLLs unload.
- Our targets build with `/W4 /WX /permissive`. The SDK's generated code emits warnings
  (C4315, C4789) that aren't ours.
- The LExSDKv2 submodule tracks the `RVA` branch (hardcoded RVAs for 2.0.0.48602). The plugin
  fails closed on any other exe version, and (since research/34 stage 4) unless every address in
  `engine/Addresses.hpp` is where the table says (`core/Exe`: .pdata bounds and byte patterns; the log names each one
  that moved). A new raw address goes in that table with a pattern (`tools/rva-patterns.py`); ctest `mevr-rva-table`
  fails if a `k...Rva` constant isn't in it.

## Systems: where each one is documented

Each system's design, settings, logs, console commands and research notes are in one file of `docs/systems/`, moved there
verbatim from this file on 2026-11-27 (an older note that cites "CLAUDE.md's ..." means the section now there). **Document a
system in its file there, not here**: this file keeps the rules every session needs and this map, and ctest `mevr-claude-md`
(`tools/check-claude-md.py`) holds it to its size budget and checks the map. Read a system's file before changing the
system, and its row in docs/trilogy-parity-ledger.md before porting it.

| File | What it holds |
|---|---|
| [renderer.md](docs/systems/renderer.md) | Halcyon's renderers on the three games: LE1's keys, recenter and ini save, the one supported configuration, Halcyon's own menu, LE3's and LE2's host renderers, ME2's HDR swap chain, our quads and the HUD panel on ME2, our own renderer's dev hotkeys |
| [main-menu.md](docs/systems/main-menu.md) | Our RmlUi menu: opening and the pause, the top bar into the game's menus (Game menu, Leave), the pointer, its sections, the offline preview |
| [stereo-and-image.md](docs/systems/stereo-and-image.md) | Life-size (metric) stereo, colour per headset and the HDR tonemap, FSR upscale, the per-eye depth layer |
| [performance.md](docs/systems/performance.md) | Performance modes, frame timing (perf-probe), measuring without a person, the render levers (sharePass 5, Umbra, kept shader states, the second eye's screen-space matrices) |
| [hands-and-body.md](docs/systems/hands-and-body.md) | VRIK: arm IK through root motion and in the drawn frame, the forearm's twist, guided calibration, the body under the player, the body at the player's size (floor lock), hand contact, the gun in either hand, fingers, camera shakes and collision, body bounds |
| [weapons.md](docs/systems/weapons.md) | Grenades and melee, the level camera, aim assist and the gun kick, body holsters (only holsters draw), the vent, sights and scopes, the scope capture |
| [input-and-movement.md](docs/systems/input-and-movement.md) | The controllers as Xbox pad 0, cover (no snapping, VR cover, scripted cover), the crouch, the sprint, ME2's vault, the drawn weapon's stance and walking, comfort (turning, vignette, walking direction) |
| [cinema-screen.md](docs/systems/cinema-screen.md) | Conversations and cutscenes on the 3D cinema screen |
| [conversations-world.md](docs/systems/conversations-world.md) | First-person conversations and moments: placement, walking, the circle, the squad, looks, flowing scenes, exits, voices, the body in scenes, the audit and its tools |
| [audio.md](docs/systems/audio.md) | OpenAL Soft's HRTF in place of the game's OpenAL; people and the gun placed on foot |
| [game-ui.md](docs/systems/game-ui.md) | Start and front end, the HUD panel, HUD pieces, use labels (A), the game pointer, the galaxy map, game screens in the room, the omni-tool menu |
| [mako.md](docs/systems/mako.md) | The Mako's aim, its controls and the cockpit |
| [squad.md](docs/systems/squad.md) | Squad weapons (the left trigger), squad context and orders, placement by the B arc |
| [voice-and-thespian.md](docs/systems/voice-and-thespian.md) | Voice orders (the recognizer, the model tier, the menu's Voice page), Thespian mode |
| [powers.md](docs/systems/powers.md) | The power wheel, the lock and the push, self-cast gestures, biotics, the power VFX, the arcs round cover |
| [installer-and-release.md](docs/systems/installer-and-release.md) | MEVR Setup, one installer for the three games, reports, the shipped defaults, release engineering |
| [build.md](docs/systems/build.md) | Cold builds and the third-party cache, the VR game settings and the engine's SystemSettings |
| [engine-access.md](docs/systems/engine-access.md) | Script-level hooks' wait, the reflection layer and kept pointers, the encrypted `.text`, Ghidra |
| [settings-file.md](docs/systems/settings-file.md) | The shared settings file and the ini parsing rules |
| [repo-tools.md](docs/systems/repo-tools.md) | `tools/motion`, `tools/rig` and `tools/qa-combos` as this file described them |
| [localization.md](docs/systems/localization.md) | MEVR's own text in the player's language: the .po catalogs, `Tr`/`TrF` in C++, the menu's lookup, `[Menu] language`, `tools/i18n.py` |

## The test loop

- **See what the headset shows, record and replay a session, run console commands, trace script calls: the skill
  `test-loop`** (the section that was here). Unattended runs: the skills `fake-headset-run` (LE1) and `sequel-run` (LE2,
  LE3); frame timing: the skill `perf-measurement` and [docs/systems/performance.md](docs/systems/performance.md); after a
  crash, a hang or a load that never finished: the skill `crash-triage`.
- **Never judge a load by console answers** (the console answers on a loading screen): run `tools/game-watch.ps1
  -UntilWorld` after any action that can start one (gotchas/console-answers-during-a-stuck-load).
- The request files (`console.request`, `snapshot.request`...) are a development-build feature: a players' (`build-mono`)
  deploy reads them only with `[Debug] requests = 1`.

## Gotchas

- **The long forms live in [docs/knowledge/gotchas](docs/knowledge/gotchas/index.md)** (OKF, since 2026-10-30, after
  motion blur bit a third time under a third name): symptom, cause, check, fix in place, the dates each bit. Read it
  when something looks familiar; add the date when it bites again. The bullets below are the short forms.
- **The runtime limits swapchains** (XR_ERROR_LIMIT_REACHED, -10, past 16 a session on SteamVR whatever their size, `tools/swapchain-probe`; Halcyon holds 4; 2026-11-06:
  the calibration's targets, then the omni-tool's rail, the sights, the galaxy map and eight more went missing one after
  another, each owner having given up for the session): **make every swapchain through `plugin/Swapchains`** (`swapchains::
  Create` with an `evict` that lets go and redraws when made again; rules `core/vr/SwapchainBudget`, unit-tested): a refusal
  frees ours not shown for a second at that frame's end and the owner asks again next frame (else every 2 s; the calibration's
  are Essential); never latch a refusal for the session; share one swapchain between a quad's looks. Log `swapchains:`
  (every live one at a refusal), snapshot `"swapchains"` (gotchas/openxr-swapchain-limit); test with `[Debug] swapchainCap = N`
  (ours past N refused as the runtime would; checked on the fake headset 2026-11-06).
- **Nothing waits in the ExitProcess hook, and the game's static locks are never deleted** (research/36 "The fault at
  quit", gotchas/quit-time-fault-in-a-deleted-lock): the game's teardown destroys a thread library's global mutex
  (exe+0x1BA22C0) under its running worker, so any wait in the hook (the mod's shutdown 2026-10-25, the voice joins
  2026-11-05 to 11-13) crashed every quit at ntdll+0x1A12D. `plugin/KeptLocks` skips deleting critical sections in the
  exe's image; the hook ends the process with TerminateProcess; a fault after `crash::NoteProcessExit` goes to
  `crash-exit.txt` (no crash offer, no APPCRASH). Thread joins at unload: `host::StopWorkersForUnload`, detach only.
- **A file just written is busy for a moment** (antivirus): a rename, replace or delete of it fails now and then with error 5
  or 32. The installer's file steps go through `Retrying` / `RemoveFile` (`src/install/Manifest.cpp`); mevr-tests failed 3 runs
  in about 80 until 2026-11-06 (gotchas/fresh-file-busy-for-a-moment).
- Don't `cd` in Bash tool calls; it moves the session's working directory. Use absolute paths.
- An inline `python - <<'EOF'` loses one backslash of every pair (the Bash tool); write scripts with backslashes to a file.
- `Windows.h` macros eat ordinary names (`SetProp`, `far`, `near`, `min`, `max`): don't name ours after them; build `build-mono/` too.
- **Our settings file is `%LOCALAPPDATA%\MEVR\settings.ini`, one for the three games, the host's and the mod's**:
  `[<section>]` is the three games', `[<section>.LE1/.LE2/.LE3]` overrides the keys it names, and which keys are per game is
  a rule (`PerGame()`). Read it with `vr::settings_file::Load` / `Int` / `String` / `Section`, write it with `Write` /
  `Apply` / `Append`, never with Win32's profile API or `std::ofstream`; numbers through `ini::Number` / `ini::Fixed` /
  `std::format`, never `strtod` / `sscanf` / `%f`; paths to text through `ini::Utf8(path)`, never `path.string()`; folders
  next to the ASI from `engine::AsiDir()` ([docs/systems/settings-file.md](docs/systems/settings-file.md)).
- **New engine access goes through our reflection layer `src/ue3/`** (research/34: `ue3::ClassRef`, `FieldRef`,
  `FunctionRef`, `ue3::Params` + `ue3::runtime::Call`), never LExSDKv2. Every class, field, function or parameter you
  resolve needs a row in `engine/ReflectCheck`; a failed lookup stands the feature down with a log line. An object you will
  write later is a `ue3::Kept`, written only through `Live()` (`IsAlive` says yes for another object at the same address);
  walk the world's pawn list with `LivePawns` ([docs/systems/engine-access.md](docs/systems/engine-access.md),
  gotchas/kept-pointer-another-object).
- **ProcessEvent skips any native with an opcode of its own** (`UFunction.iNative` != 0: `Trace`, `Destroy`, `SetLocation`, `SetOwner`...):
  `ue3::runtime::Call` clears the index for its call, so always call through it (gotchas/process-event-skips-opcode-natives).
- **Never call LExSDKv2's generated function wrappers** (e.g. `USceneCaptureComponent::SetFrameRate`).
  All 5,301 LE1 native wrappers do `FunctionFlags |= ~0x400` (meant `&=`), which permanently sets
  every flag on that UFunction. Find the UFunction yourself and call ProcessEvent directly.
  Class layouts, `StaticClass()` and `IsA()` are fine.
- **Never write Shepard's `Camera` or `God` bone** (VRIK): LE1's camera hangs off them through
  `SpaceBases`, so the view would follow the body (research/18). `engine/BonePose` skips them
  (`Request::keep`); any whole-body move must exclude them (research/14, "Camera hook bones").
- The exe's `.text` is encrypted on disk (EA DRM): check RVAs with `tools/verify_rvas.py`, read native code with Ghidra
  (`tools/ghidra/decompile.ps1`), never commit dumps or spliced exes (the skill `native-code`,
  [docs/systems/engine-access.md](docs/systems/engine-access.md)).
- Windows PowerShell 5.1 turns native stderr (e.g. git progress) into errors under
  `$ErrorActionPreference = 'Stop'`. Check `$LASTEXITCODE` instead.
- msbuild isn't on PATH; use a VS developer shell or CMake.
