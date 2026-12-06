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

## The passes, in the order that built the installed package

The game's installed chase package (in `DLC_METR_Patch01`, the Community Patch's copy, which wins over `DLC_EXP_Part01`) is
`003E7CAA...` (SHA-256), from 2026-11-26 19:46. Each pass reads the previous pass's package; after each, `toc <PCConsoleTOC.bin> <new .pcc> <out>` writes the DLC's
`PCConsoleTOC.bin` with the new size.

| # | Verb | Adds | Inputs besides the package | Lab output (hash prefix) |
|---|------|------|---------------------------|--------------------------|
| 0 | | the Community Patch's stock package | | `4E0ABD00` (base DLC's: `69F6BF6C`) |
| 1 | `attach-build <pcc> <cabin.glb> <out>` | the authored cabin mesh on the taxi | the cabin glb from the Blender master: **game mesh + our edits** | `le2-game-v002\attached` `2F033004` |
| 2 | `passenger-chassis-build <pcc> <cinematic .pcc> <folder> <out> [<extra>]` | Liara seated in the cabin, fitted reaches | the player's cinematic package; `passenger-motion.json` (fitted from the game's animation), `passenger-menu.glb` (ours) | `chassis-aligned-passenger-v002` `0D6E3D11` |
| 3 | `clear-glazing <pcc> <out>` | the windshield's draw section off | | `chassis-aligned-clear-view` `B90EBA7B` |
| 4 | `floor-build <pcc> <maps> <out> <ME2 folder>` | the refinished floor (v014) | atlas PNGs and masks: **edits of the game's texture** | `cockpit-floor-v014\game-candidate` `A58A4FCB` |
| 5 | `carcontrol-build <pcc> <cinematic .pcc> <motion.json> <out>`, then `carcontrol-amber-build <pcc> <shader> <out>` | Liara's console hologram (the game's own emitter), amber | the player's `BioD_Exp1Lvl1_710Cutscene2.pcc` (donor); a tinted pixel shader: **the game's compiled shader, recoloured** | `liara-cinematic-menu\game-candidate` `94EE74E8`, `game-amber` `C016663D` |
| 6 | `hub-build <pcc> <assets> <out>` | the steering hub's own satin material | `hub-triangles.json` (**the game's hub geometry**), `Hub_BaseColor.png` (a bake of the owner's hub material) | `steering-hub-v015\game-candidate` `F76A5709` |
| 7 | `rear-seat-build <pcc> <clip .pcc> <assets> <out>` | the rear squadmate (Hammerhead's proxy) | `MEVRSkycarRearSeat.uc` (here), `rear-registration.json` (our numbers), the player's clip package | `skycar-rear-squadmate\game-stable` `5F834936` |
| 8 | `liara-cue-build <pcc> <ME2 folder> <script> <out>` | Liara's cue observer and chase pose blend | `MEVRSkycarLiaraCues.uc` (here) | `skycar-liara-cue-priority\game-release` `003E7CAA` |

**Checked (2026-12-06):** pass 8, run by this tool from pass 7's package with `MEVRSkycarLiaraCues.uc` (the lab's or this
folder's copy), gives `003E7CAA...` byte for byte: the port is faithful and that pass deterministic. **[verify]** Passes 1-7:
their argument lists above are read from the code (`Program.cs`) and the lab's folders, not from a recorded command; each
needs the same check against its lab output before the passes become one `build` verb. The lab's other verbs (`build`,
`stock-material-build`, `passenger-build`, `liara-face-*`, the inspectors) were experiments or tools and are kept until then.

## What may ship and what must be built on the player's machine

- **Ours, may ship:** this code; the two `.uc` classes; `passenger-menu.glb`; `rear-registration.json` and the seat numbers; the
  steering grips and hub material (the owner's own model, 2026-12-06); the cockpit electronics in `SkycarCockpit.sky`
  (`le2-first-person-v001\export_electronics.py`: the grips, the display artwork drawn by `cockpit-handoff-v013\draw_displays.ps1`,
  the amber trim modelled in Blender).
- **The game's, built from the player's files at install:** the cabin mesh (the cutscene taxi with our edits: the door trim,
  pillar, dash channel), the floor atlases, the recoloured console shader, `hub-triangles.json`, and `SkycarCockpit.sky`'s
  v015 ring layer (`add_fixed_hub_projection.py` appends the game's 4,080 hub triangles). Each becomes a recipe applied to the
  player's own data (the edits as operations, not the edited data), as `tools/rig` builds the moving bodies.

## Toward players (docs/systems/installer-and-release.md "The moving bodies" is the pattern)

1. **This folder** (done 2026-12-06: the passes ported, pass 8 reproduced). Next: reproduce passes 1-7, then one `build` verb
   for the chosen chain and a self-test.
2. The game-derived inputs above become recipes over the player's files; `SkycarCockpit.sky` ships without its ring layer or
   gets it at install.
3. The package the game loads is patched: the Community Patch's if installed, else the DLC's; an unknown hash (another mod) is
   skipped with a message.
4. MEVR Setup's opt-in step (a players' build of this tool, as `Rig.csproj -p:MevrPlayers=true`), its TOC entry, Uninstall and
   Repair; the host turns the skycab camera on only when it finds the built package.
5. Release gates: the full chase on the fake headset, the 2026-11-26 spawn crash (docs/le2-skycar-research.md), Shepard's
   seated hands, the owner's headset run.
