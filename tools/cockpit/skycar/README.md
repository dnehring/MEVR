<!-- SPDX-License-Identifier: GPL-3.0-only -->
# ME2 Skycab

For the player release use the v022 Setup section below. The chase patching tools in this directory
are for local development. Setup leaves the installed chase mission and exterior intact.

## Historical chase package builder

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
| 10 | `interior-build <pcc> <ME2 folder> <out> [name=value ...]` (`-Interior`, `-NearField`) | the cabin's own finishes (InteriorMaterials.cs): each zone a copy of the game's vehicle material with our textures, no reflection; with the near-field also leather, stitching, the woven floor, the baked dash and the charcoal hub | `nearfield=<folder>` (below) | none (2026-12-08 on) |

**The near-field cabin** (2026-12-09, `blender/`): `nearfield.py` rebuilds the parts within the driver's reach on the lab's
v013 scene (the dash, its parting groove and the console's trim pattern baked to two 2048x1024 textures, the hub's leather
sleeve, the console's leather patch, the gauge pocket, the door trim, the woven floor mat); `export_taxi.py` joins it into
pass 1's `taxi.glb` (ten material slots in a fixed order, which pass 1 checks; 48,346 of the game's 65,536 vertices) and
writes `nearfield\` beside it: the dash's two bakes, one 72 mm tile of the woven floor baked from its own material, and
`finishes.json` (the colours, the hub's tint). `build-chase.ps1 -NearField <that folder>` builds from it and runs pass 10 with
it. Checked offline 2026-12-09: all ten passes pass (the hub pass still finds its 4,080 triangles), and the cabin read back
out of the package (`mesh-export`, `texture-export`) renders like the export; the lab's own cabin still builds the same
package as before. **Seen in the game 2026-12-09** (the fake headset, `skycar-chase.ps1`, the run's `LE2MEVR.ini` given
`[Experimental] SkycarFirstPerson=1`: a run uses that file alone, not settings.ini): every material of ours first rendered
the same pale grey-blue whatever its colour, the near-black charcoal hub included, as the graphite trim had on 2026-12-08. The
vehicle shader needs `Specular_Stack` B high for its diffuse map to show (the game interior's spec map: about 199); ours had
0. With 199 (`trimSpecB`, now the default, on every finish, the near-field's and the hub's) the dash is graphite, the hub
charcoal, the leather and the woven floor read. `texture-mips <pcc> <texture>` (each mip's storage and mean colour) and
`material-graph <pcc> <material>` (the cooked graph: only the normal and specular links survive cooking) were the checks.

**The owner's second look (2026-12-09/10):** below the patch the console was another material and the floor the mat set in the
old carpet (step `lower`: the console's base, the tunnel and the game console's last faces in the dash's graphite polymer,
which `export_taxi.py` draws with the dash's own material on a plain patch of its bakes; the footwells' whole tub in the mat),
and no white pattern on the console at all (step `trim` out of the defaults). v018 is the build from v013 with both.

**The third look (2026-12-10):** at the dash's left end the street showed through a slot to the door (step `seal`: the dash's
end slice carried outboard as a ribbon of its polymer until it meets the door's trim or the body, 1.2 cm past it); along the
left sill the floor's weave ran up the wall (step `lower`: the tub's walls take the polymer, the mat stays on the floor); the
door's navy didn't mix with the graphite dash (step `doorcard`). Seen in the game (v019), the alternating pattern was the
game's navy roof atlas, a weave, on the doors' cabin side: the door trim's top and the car body's own door panels. Every face
of it facing the driver's eye (the trim whole, the body's below the window's sill on both sides) takes the polymer. On v020
the owner drew where the dash should end (a red line): the seal's ribbon had made a strange crease, notched where one point
met the door nearer and hanging below the dash's lower edge. Step `edge` cuts the dash's end outboard of the flight display
at the plane through the eye and the display's bottom line (that line continued to the door as the driver sees it), and
`seal` carries out only what is above it, each point as far as the farthest of its neighbours (the excess runs into the
door, which hides it). From the eye, rays toward what was cut away meet the footwell's floor, the polymer and the cab's
sides, one-sided as the game draws them: nothing open to the outside. v021 is the build from v013 with all of it.

**The driver's flight display** (2026-12-10): the panel with the skycar's side view is gone and the gauges are live. The still
parts are drawn by `flight-display.ps1` and written into `SkycarCockpit.sky`'s layer 1 by `sky-layer.py` (it resamples as the
lab's `export_electronics.py`: the lab's own picture comes back byte for byte); the host's shader (`src/plugin/SkycarControls.cpp`,
`Gauges()`) lights the speed arc, writes the speed in km/h and fills THRUST (the forward thrust given to the game), ATTITUDE
(the nose's pitch, level at half, 30 degrees to either end) and ALTITUDE (the height between the lowest and highest of the
ride, 40 m at least), at the coordinates `flight-display.ps1` names.

The same day the owner found ALTITUDE running into the hub and the display looking mis-aligned to the driver, "like it needs
to change how it's projected": its UVs came from the lab's recess surface, so the picture followed that surface's layout
and leaned when seen from the seat, and the rebuilt hub sleeve now hides the recess's middle. `blender/project_display.py`
gives layer 1 new UVs projected from the driver's eye onto a plane square to it, the picture's arch frame laid over what the
eye sees of the display (rays from the eye rule out the sleeve, the bezel and the dash, `INSET` keeps the frame inside the
bezel), and reports for each of the picture's parts whether any of it would land behind the hub and the smallest shift that
clears it by `MARGIN_CELLS`. The speed cluster (its readout now inside the arc) and the bars sit in the arch's lower corners
at the places that run found, in `flight-display.ps1` and `Gauges()` alike. The hub's ring (layer 2) looked plain: its UVs
were an ellipse of about 200 x 100 texels; `hub-ring.py` maps the ring's triangles flat in the hub's own plane onto a 512 x 512
square of the layer (unused otherwise) and draws a segmented band, ticks, a thin ring, four inner arcs and a top marker there.

```powershell
powershell -NoProfile -File tools\cockpit\skycar\flight-display.ps1 -Out <Flight_Display.png>
blender -b <v019.blend> --python tools\cockpit\skycar\blender\project_display.py -- <in .sky> <projected .sky> <Flight_Display.png> [--preview <png>]
python tools\cockpit\skycar\hub-ring.py <projected .sky> <ringed .sky> [--preview <png>]
python tools\cockpit\skycar\sky-layer.py <ringed .sky> 1 <Flight_Display.png> <out .sky>
```

```powershell
blender -b --factory-startup <lab>\cockpit-handoff-v013\Illium_Skycar_v013.blend --python tools\cockpit\skycar\blender\nearfield.py -- <v016.blend>
blender -b --factory-startup <v016.blend> --python tools\cockpit\skycar\blender\export_taxi.py -- <folder> --rig <lab>\le2-first-person-v001\stock-taxi.glb
tools\cockpit\skycar\build-chase.ps1 -Inputs <inputs> -Out <out> -NearField <folder> [-Source ... -SourceToc ...]
```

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

## v022 cabin and Setup candidate (2026-12-11)

Use the editable convertible-glass scene to retain the dash grid, UVs, baked details, leather and stitches.
The flattened GLB contains the shell as well and cannot be used for this step. The regular lab chase builder
below is separate from this route. Work in a fresh local folder and use absolute paths.

```powershell
$tool = 'tools/cockpit/skycar'
New-Item -ItemType Directory "$out/package"
blender -b --factory-startup $scene --python-exit-code 1 --python "$tool/blender/export_taxi.py" -- $out --parts --door-cards
& $builder parts-build "$out/parts.glb" "$out/nearfield" $stockChase "$out/package/BIOG_MEVR_Skycab.pcc" --restyle src/game/SkycarRestyleTable.inc
& $builder leak-check $stockChase "$out/package/BIOG_MEVR_Skycab.pcc" src/game/SkycarHideTable.inc "$out/leaks"
python "$tool/hub_mesh.py" $v3Overlay "$out/package/SkycarCockpit.sky"
python tools/motion/ardy-clip.py seat-payload $generatedTake "$out/package/SkycarPassenger.mevrclip.json"
```

The **v3** overlay must already have the drawn ring texture and flight display. The exporter replaces the flight panel and ring geometry (layers 1 and 2).
The new static hub and door cards are generated together. The screen, lit rings and steering grips stay in the host.
The stock exterior, seats, glass and lower console are looked up locally. A matched set of 91 console faces gets
the dash finish from the package. The host waits for the attached pawn before accepting the native taxi for steering.
The older development taxi is still recognized. The host and mod must both be rebuilt for HostServices v55.

Stage the three reviewed files outside Git with
`tools/cockpit/skycar/stage-skycab.ps1 -Source <out>/package -Destination dist/inputs/skycab`.
The release script reads that directory for LE2 with cockpits enabled. Override it with
`-SkycabDirectory <out>/package`. The staging script checks all three hashes before copying.
Use `-NoCockpit` only for builds deliberately excluding vehicle assets.
Setup installs, records and repairs the PCC in CookedPCConsole, its ME2 TOC entry and the overlay and compact passenger clip in ASI.
There is no download from a developer machine, game package
rebuild or standalone .NET dependency for the player. The PCC and overlay default the cabin on. A missing passenger clip is reported separately.
An explicit Experimental SkycarFirstPerson=0 keeps the chase camera. The lab SkycarShell override is independent.

See research/130 section 8 for the asset review. The owner accepted the fitted v022 profile on 2026-12-11.
Test the actual stock chase with both eyes, both door seams under lean, the console join, hands, gauge registration,
passenger and camera release. A passed leak check detects newly exposed holes but cannot detect interpenetration
or establish frame time. No game assets, overlay binaries or test outputs belong in git.

## Our parts package, its hide table and the leak check (research/130 5b, 5e, 5f)

```powershell
blender -b --factory-startup <v022.blend> --python tools\cockpit\skycar\blender\export_taxi.py -- <folder> --parts
mevr-skycar.exe parts-build <folder>\parts.glb <folder>\nearfield <stock chase .pcc> <folder>\package\BIOG_MEVR_Skycab.pcc
mevr-skycar.exe hide-list <chase .pcc> <stock chase .pcc> <out .json> 0.5 "1,2,3,4,near:5@<our .pcc>" src\game\SkycarHideTable.inc [<check .obj>]
mevr-skycar.exe leak-check <stock chase .pcc> <our .pcc> src\game\SkycarHideTable.inc [<image folder>]
```

`--parts` gives our dash its skirt (`dash_skirt`: the outline carried on 6 cm, its ends toward the doors), keeps the
passenger recess's back panel. `hide-list` writes no table that opens a hole: it runs the leak check first and fails naming the
hidden triangles the rays see out through. `leak-check` casts 8,192 rays from a 3x3x3 grid of heads round each of the four
seats' eyes (driver, front passenger, rear left, rear right) through the game's car with the table's triangles hidden and our
parts added, and fails on any ray that sees out where the game's car alone is closed (glass counts as closed; a head that sees
out of the game's car alone in more than 1 ray of 20 is outside the cabin and is named, not counted). For each hole it prints the
hidden triangle the ray would have met, an example ray, and that triangle's edges with what the game's car joins across each
(an edge with a kept neighbour is where our parts must reach); with an image folder, `leak-<seat>.png` maps every direction
(red ours, yellow the game's own, blue glass). The fix for a hole is in our parts, never game faces kept: those draw the game's
dash over ours.

**The game's console in our material** (research/130 5g): the game's own console and tunnel faces keep their shape and draw in
our dash's material, with no game geometry in our package.

```powershell
mevr-skycar.exe restyle-list <stock chase .pcc> <faces .json> src\game\SkycarHideTable.inc src\game\SkycarRestyleTable.inc [tolerance]
mevr-skycar.exe parts-build <folder>\parts.glb <folder>\nearfield <stock chase .pcc> <out .pcc> --restyle src\game\SkycarRestyleTable.inc
```

`restyle-list` matches the faces (a JSON list of triangles, three taxi-frame corners each; v022's tunnel and console base, research/130 5g) to the car's
triangles and writes their numbers plus the hashes and size of the car's skinned vertex buffer. `--restyle` appends one section
in the dash's instance to our mesh: a placeholder per listed triangle, its three corners on one integer point (drawn as nothing)
and its tangents marked. In the game the host fills that section from the player's own car when our package's buffers are made
(HostServices v54, `game/SkycarRestyle`), and the mod hides the car's copies only once both fills were done. `hide-list` counts
only our real parts; `leak-check` finds the table beside the hide table, does the same fill and judges with the originals hidden.

## What may ship (superseded 2026-12-10)

**The owner, 2026-12-10: no players' build.** MEVR ships no .NET runtime and builds nothing on the player's PC, so the
sections below (a recipe and a players' build of this tool, run by MEVR Setup) are no longer the route. The game draws its own
cars from the player's files; we ship only our own interior in a package of ours and change the level at run time:
[research/130](../../../research/130-skycab-own-interior.md) has the inventory of v022 by owner, the routes and the order. This
folder stays the development build of the lab's chase (`build-chase.ps1`) until that route replaces it.

### The earlier plan: what may ship and what must be built on the player's machine

- **Ours, may ship:** this code; the two `.uc` classes; `rear-registration.json` and the seat numbers; the
  steering grips and hub material (the owner's own model, 2026-12-06); the cockpit electronics in `SkycarCockpit.sky`
  (`le2-first-person-v001\export_electronics.py`: the grips, the display artwork drawn by `cockpit-handoff-v013\draw_displays.ps1`
  and, for the driver's display since 2026-12-10, `flight-display.ps1` here,
  the amber trim modelled in Blender).
- **The game's, built from the player's files at install:** the cabin mesh (the cutscene taxi with our edits: the door trim,
  pillar, dash channel), Liara's fitted motion (`passenger-motion.json`, from her stock seated clip), the floor atlases, the
  recoloured console shader, `hub-triangles.json`, and `SkycarCockpit.sky`'s
  v015 ring layer (`add_fixed_hub_projection.py` appends the game's 4,080 hub triangles). Each becomes a recipe applied to the
  player's own data (the edits as operations, not the edited data), as `tools/rig` builds the moving bodies.

### Toward players, the earlier plan (docs/systems/installer-and-release.md "The moving bodies" was the pattern)

1. **This folder** (done 2026-12-06): the passes ported, the chain reproduced against the lab pass by pass and as a whole, one driver (`build-chase.ps1`). Left: the DLC-only source, and a self-test once the inputs are recipes (step 2).
2. The game-derived inputs above become recipes over the player's files; `SkycarCockpit.sky` ships without its ring layer or
   gets it at install.
3. The package the game loads is patched: the Community Patch's if installed, else the DLC's; an unknown hash (another mod) is
   skipped with a message.
4. MEVR Setup's opt-in step (a players' build of this tool, as `Rig.csproj -p:MevrPlayers=true`), its TOC entry, Uninstall and
   Repair; the host turns the skycab camera on only when it finds the built package.
5. Release gates: the full chase on the fake headset, the 2026-11-26 spawn crash (docs/le2-skycar-research.md), Shepard's
   seated hands, the owner's headset run.

### Passenger validation on the stock taxi

Use `build-chase.ps1 -PassengersOnly` in a private output directory for a developer comparison with the cinematic.
This skips the legacy cabin and keeps the stock taxi mesh. The optional `-PassengerRecipe` input decodes the
authored motion changes and shader changes against matching local game data. Use a fresh output directory.
Keep the recipe, decoded data and rebuilt level local. Setup does not run this tool. Verify both eye captures
with the stock chase separately, since the passenger actors in the rebuilt level override the runtime fallback.

For the normal installer path, leave the chase package untouched. The runtime loads the cinematic emitter and
seated loop from the installed DLC. Check `mevr skycarshell passenger status` for DP_Shuttle_Front_Right and
CarControl. See research/130 section 11 for the portable fallback test.
