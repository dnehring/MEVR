<!-- SPDX-License-Identifier: GPL-3.0-only -->
# ME2's skycab chase package: `mevr-skycar`

Builds the first-person skycab cabin into Lair of the Shadow Broker's chase level, `BioD_Exp1Lvl2_100Carchase.pcc`, from the
player's own game files. The host's driver-seat camera (`[Experimental] SkycarFirstPerson`, `src/plugin/HalcyonLe2.cpp`), the
seat and controls (`src/game/SkycarSeat`, `src/plugin/SkycarControls`) and Liara's lip sync are on main; this tool makes the
package they expect. Its passes are the skycar lab's (2026-11-17 to 11-27, `local-tools\lair-skycar-source`, local only),
moved here on 2026-12-06 as step 1 of shipping the skycab to players (the plan at the end). It uses Legendary Explorer's
library (GPL-3.0, NOTICE.md), so this folder is GPL-3.0.

**Everything it reads or writes is game data: packages, meshes, textures and exports stay local, never committed or shipped.**
Only this folder's code and the two UnrealScript classes it compiles in (`MEVRSkycarRearSeat.uc`, `MEVRSkycarLiaraCues.uc`)
are in git.

```powershell
dotnet build tools/cockpit/skycar/SkycarPackage.csproj -c Release -o tools/cockpit/skycar/bin/out
$env:MEVR_GAME_ROOT = 'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition'   # Oodle from the game
tools\cockpit\skycar\bin\out\mevr-skycar.exe <verb> <input .pcc> <arguments...>
```

Legendary Explorer is found in its own folder (`SkycarPackage.csproj`'s `LexDir`: ME3Tweaks Mod Manager's nightly under
`mod-manager\`, as `tools/rig`), or `MEVR_LEX_DIR`. Every build pass takes a fresh output path with the input's file name and
refuses to overwrite.

## One build: `build-chase.ps1`

```powershell
tools\cockpit\skycar\gather-lab-inputs.ps1 -Inputs <folder>        # the game-derived inputs, from the skycar lab (local)
tools\cockpit\skycar\build-chase.ps1 -Inputs <folder> -Out <folder> [-Source <stock chase .pcc> -SourceToc <its table>] [-Expect <.pcc>]
```

Runs the passes below in order, each in its own `mevr-skycar` process, then writes the DLC's `PCConsoleTOC.bin` with the new
size (`toc`). The source defaults to the chase package the game loads (the Community Patch's, `DLC_METR_Patch01`, which wins
over `DLC_EXP_Part01`) and must be one of the two known stock files; while the game has a built package installed, pass the
lab's backup of the stock one (`le2-game-v002\community-package-backup`). `-Expect` compares the result at the end.

| # | Verb (as `build-chase.ps1` runs it) | Adds | Inputs besides the package | Lab output |
|---|------|------|---------------------------|------------|
| 0 | | the Community Patch's stock package | | `4E0ABD00` (the DLC's: `69F6BF6C`) |
| 1 | `stock-material-build <pcc> taxi.glb <out>` | the authored cabin mesh on the taxi, the game's own materials | `taxi.glb` (the lab's `Skycar_v013_TaxiPrototype.glb`: **the game's cutscene taxi + our edits**) | `le2-game-v002\native-finish` |
| 2 | `passenger-chassis-build <pcc> <710Cutscene2_LOC_INT.pcc> <folder> <out> <the DLC's chase .pcc>` | Liara seated, her fitted reaches, aligned to the chassis | the player's cutscene package (her `DP_Shuttle_Front_Right` clip); `passenger-motion.json` (**fitted from the game's animation**); the last argument maps the pass's export numbers, which are the DLC package's | `le2-game-v002\chassis-aligned-passenger-v002` |
| 3 | `clear-glazing <pcc> <out>` | the windshield's draw section off | | `le2-game-v002\chassis-aligned-clear-view` |
| 4 | `floor-build <pcc> floor <out> <ME2 folder>` | the refinished floor (v014) | `Floor_Diffuse.png` and the two masks: **edits of the game's atlases** | `cockpit-floor-v014\game-candidate` |
| 5 | `carcontrol-build <pcc> <710Cutscene2.pcc> passenger-motion.json <out>` | Liara's console hologram (the game's own emitter) | the player's cutscene package (the donor emitter) | `liara-cinematic-menu\game-candidate` |
| 6 | `carcontrol-amber-build <pcc> CarControl_Amber.dxbc <out>` | the console in amber | **the game's compiled pixel shader, recoloured** | `liara-cinematic-menu\game-amber` |
| 7 | `hub-build <pcc> hub <out>` | the steering hub's own satin material | `hub-triangles.json` (**the game's hub geometry**), `Hub_BaseColor.png` (a bake of the owner's hub material) | `steering-hub-v015\game-candidate` |
| 8 | `rear-seat-build <pcc> <710Cutscene2_LOC_INT.pcc> <assets> <out>` | the rear squadmate (Hammerhead's proxy) | `MEVRSkycarRearSeat.uc` (here), `rear-registration.json` (our numbers), the cutscene's `DP_Shuttle_Rear_Right` clip | `skycar-rear-squadmate\game-stable` |
| 9 | `liara-cue-build <pcc> <ME2 folder> MEVRSkycarLiaraCues.uc <out>` | Liara's cue observer and chase pose blend | `MEVRSkycarLiaraCues.uc` (here) | `skycar-liara-cue-priority\game-release`, installed (`003E7CAA`) |

**Checked (2026-12-06), `mevr-skycar compare` against the lab's folders:** each pass, run from this chain's own previous output,
holds the same content as the lab's output (every export's properties and binary, textures by their decoded mips); the full
`build-chase.ps1` run from the stock Community Patch package holds the same content as the package installed in the game. Pass
9 alone, from the lab's pass 8 package, is byte for byte the installed file.

**Why "the same content" and not the same bytes:** passes 1, 2, 6 and 7 mint fresh GUIDs (TaxiPatch's swatch textures and
materials, Legendary Explorer's shader-map copy, the hub's material), so no two runs of them are byte-identical, the lab's own
included (two runs of pass 1 differ in 144 places). `compare` sets aside exactly that: Guid structs in properties, and binary
differences only inside 16-byte windows where at least 13 bytes differ (a minted GUID); a changed reference, index or size
still counts. It tells the lab's `taxi` and `native-finish` builds apart (one material reference in the mesh). The DLC table
differs only in the size it records (the GUIDs compress differently: 43,880,707 bytes against 43,880,727).

The lab's other verbs (`build`, `attach-build`, `passenger-build`, `passenger-body-build`, `liara-face-*`, `rear-seat-clip`,
the inspectors) were its experiments and tools; the chain doesn't use them. The Lair-only Community Patch source is the only
one checked: the passes against the DLC's stock package (players without the Community Patch) are **[verify]**.

## What may ship and what must be built on the player's machine

- **Ours, may ship:** this code; the two `.uc` classes; `rear-registration.json` and the seat numbers; the
  steering grips and hub material (the owner's own model, 2026-12-06); the cockpit electronics in `SkycarCockpit.sky`
  (`le2-first-person-v001\export_electronics.py`: the grips, the display artwork drawn by `cockpit-handoff-v013\draw_displays.ps1`,
  the amber trim modelled in Blender).
- **The game's, built from the player's files at install:** the cabin mesh (the cutscene taxi with our edits: the door trim,
  pillar, dash channel), Liara's fitted motion (`passenger-motion.json`, from her stock seated clip), the floor atlases, the
  recoloured console shader, `hub-triangles.json`, and `SkycarCockpit.sky`'s
  v015 ring layer (`add_fixed_hub_projection.py` appends the game's 4,080 hub triangles). Each becomes a recipe applied to the
  player's own data (the edits as operations, not the edited data), as `tools/rig` builds the moving bodies.

## Toward players (docs/systems/installer-and-release.md "The moving bodies" is the pattern)

1. **This folder** (done 2026-12-06): the passes ported, the chain reproduced against the lab pass by pass and as a whole, one driver (`build-chase.ps1`). Left: the DLC-only source, and a self-test once the inputs are recipes (step 2).
2. The game-derived inputs above become recipes over the player's files; `SkycarCockpit.sky` ships without its ring layer or
   gets it at install.
3. The package the game loads is patched: the Community Patch's if installed, else the DLC's; an unknown hash (another mod) is
   skipped with a message.
4. MEVR Setup's opt-in step (a players' build of this tool, as `Rig.csproj -p:MevrPlayers=true`), its TOC entry, Uninstall and
   Repair; the host turns the skycab camera on only when it finds the built package.
5. Release gates: the full chase on the fake headset, the 2026-11-26 spawn crash (docs/le2-skycar-research.md), Shepard's
   seated hands, the owner's headset run.
