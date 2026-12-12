<!-- SPDX-License-Identifier: MIT -->
# 130. The skycab with our own interior: nothing of the game's shipped, nothing built on the player's PC

**The owner, 2026-12-10:** "The bundling/build approach with packaging .net for MEVR is not acceptable", and "We don't care
about the exterior since that belongs to the game and in VR we don't see it". So the cabin is no longer the game's taxi
rebuilt into the chase package on the player's machine (`tools/cockpit/skycar` "The players' build", commits 2859fcef,
fdc6da10, 97e5f533). The game draws its own cars from the player's own files; MEVR ships only what we made, in a package of
our own, and the mod changes the level at run time. Retopologising or re-texturing the game's mesh (e.g. through Tripo) does
not make it ours, and uploading it to a service would send game data out.

This note is the inventory of v022 (the near-field as of b3eebc68, `local-tools\lair-skycar-source\nearfield-v022`) by
owner, the route for each part, and the order of the work. Facts marked **[verify]** are not checked yet.

## 1. What the player already has

Both of the chase's car meshes are in the player's own chase package (`DLC_EXP_Part01\CookedPCConsole\
BioD_Exp1Lvl2_100Carchase.pcc`, and the Community Patch's copy), read with `mevr-skycar mesh-sections` (2026-12-10):

| Mesh | Export | Vertices | Triangles | Sections (LOD 0) | Bones |
|---|---|---|---|---|---|
| `biog_apl_veh_ambient01_l.AsariCinematic.CIN_VEH_FlyingCar_World` (the cutscene car: our cabin's source) | #22146 | 9,056 | 9,946 | 0 `CIN_VEH_AsariCar_Skel_MAT_1a` 3,519 · 1 `MAT_2a` 6,212 · 2 `MAT_3a` 215 | 11 |
| `biog_veh_taxi.InGame.VEH_TXI_MDL` (the taxi the player drives) | #22162 | 2,363 | 3,574 | 0 `MAT_1b` 1,278 · 1 `MAT_2b` 2,122 · 2 `MAT_3a` 174 | 62 |

The cutscene car is loaded with the level already (the ambient cars use it). So the detailed cabin needs no shipping: the mod
can draw the player's own copy in place of the taxi's plainer one. Section 1 (`MAT_2a`) holds the whole interior: dash, hub
surround, console, seats, door insides and floor share it, so a run-time change to it is all or nothing per section unless
the mod edits triangles (section 3, route C).

## 2. The inventory (the handoff scene v013 against v022)

Counted per object and per material with `sections_census.py` (Blender, faces per material slot) on
`cockpit-handoff-v013\Illium_Skycar_v013.blend` and `nearfield-v022\Illium_Skycar_v022.blend`. The lab had split the cutscene
car's faces into named materials before the near-field work; the game's own mesh has only the three sections above.

| Part | Whose | What v022 does | Route |
|---|---|---|---|
| The cabin shell (the cutscene car on the taxi) | game | replaces the taxi's mesh in the package | A: the mod attaches the player's `CIN_VEH_FlyingCar_World` to the taxi's chassis, hides `VEH_TXI_MDL` |
| Old dash and hub surround (7,859 faces), console spine (134), gauge barrels, pockets, dials (170) | game | deleted from the cabin | B: covered by our parts (they sit in front), or C: hidden per triangle |
| Front floor, console base, tunnel, door cards (re-materialled faces) | game geometry, our look | moved to our materials (steps floor, lower, doorcard) | D: our own overlay meshes (a floor mat, door card panels) modelled to fit, or C plus a section of our own |
| Door trim smoothing (step door, the trim subdivided) | game shape | the game's trim made smooth | drop (keep the game's trim), or our own trim modelled to fit: the owner's call |
| `Dash \| rebuilt` (11,243 vertices), its groove and bakes | ours, but its profile was sampled from the game's dash | new surface | ship, after rebuilding it from our own section curves fitted to the space (not the game's vertices): the owner's call |
| Dash end seal, dash lip piping, console patch and stitching, hub sleeve and stitching, gauge barrels, dial faces and recess | ours | new | ship in our package |
| Vents, ports, instrument inserts, bezels, dome lamp (the lab's "Dash inserts - pass 02", "instrument inserts", "cabin lighting") | ours **[verify]**: authored in the lab, not in the cutscene mesh | unchanged | ship in our package |
| Steering grips | ours (the owner's Tripo model) | in `.sky` layer 0 | ship (`.sky`) |
| Flight display, amber piping, dome lamp, dial halos | ours | `.sky` layers 1 and 3 | ship (`.sky`) |
| The hub's orange ring | game (layer 2 is 2,592 vertices of the game's hub faces; `hub-triangles.json` 4,080 triangles) | `.sky` layer 2, the hub pass | remodel the ring as ours, then ship |
| The hub housing | game (part of the cutscene car) | recoloured satin charcoal (hub pass) | keep the game's housing as drawn; our sleeve covers its back |
| Floor atlas (`Car_Cinematic_Player_Diff` repainted, floor pass) | game texture | edited pixels | drop: our floor mat (D) replaces the look |
| Console glow (`CarControl_Amber.dxbc`, the game's shader with its colour bytes changed) | game shader | recoloured | drop the edited shader; an instance of a game parent material in our colour, or the host's own glow |
| Glass (clear-glazing pass) | game section `MAT_3a` | its material swapped | A: a whole-section material swap at run time (an instance of ours) |
| Interior finishes (interior pass: reflection, specular, colours) | game materials | parameters changed | A: whole-section instances of ours set at run time |
| Liara in the passenger seat (passenger pass: her actor cloned, Kismet show and hide) | game level | package edit | E: run time, the mod spawns and seats her |
| Her right arm reaching the console (900 frames of her clip, three bones changed) | game animation | package edit | E: our own motion (IK to the console, or a generated clip: `tools/motion`) |
| The console's cinematic emitter (copied from the cutscene package) | game effect | package edit | E: spawn the player's own emitter at run time |
| The rear seat's squadmate, Liara's cues (`MEVRSkycarRearSeat.uc`, `MEVRSkycarLiaraCues.uc` compiled in) | ours (code) over game objects | package edit | E: the same logic in the mod (C++), on the game's events |

## 3. The routes

- **A. Run-time swap of the cabin mesh.** On the taxi (`SFXVehicleHover_TaxiCab`), attach a `SkeletalMeshComponent` with the
  player's `CIN_VEH_FlyingCar_World` to the chassis (the offset the export uses: `OFFSET = (-.06574, .26040, .62530)` m in
  `export_taxi.py`, the lab's seat.json) and hide the taxi's own mesh. Whole-section materials are set on that component
  (`SetMaterial(index, MIC)`), instances of ours over the game's parents. Through `src/ue3` with ReflectCheck rows, on the game
  thread, every write journaled. The Mako cockpit's spawn and attach (`game/CockpitProbe`) is the model.
- **B. Overdraw.** Our closed dash and sleeve sit in front of the game's dash and hub surround, so what v022 deleted is hidden
  by depth. The rebuilt dash follows the old one's profile, so it is offset outward by a few millimetres (no z-fighting).
  Nothing in the engine changes. It fails only where we opened space the game filled (the recess behind the gauges, the slot
  at the door): those are checked by snapshot.
- **C. Hiding triangles.** The mod degenerates a list of the cutscene mesh's triangles (by index: our numbers, no game data)
  in its LOD 0 index buffer after the level loads, or moves faces to a section of our own. Needs the index buffer's CPU copy
  and its GPU resource re-created on the render thread **[verify: Ghidra, `FSkeletalMeshObjectGPUSkin` / `FStaticLODModel`
  index buffer re-init]**. Only if B leaves visible faults.
- **D. Overlays.** Where v022 changed a face's material (floor, console base, door cards), a thin mesh of ours lies on the
  game's surface with our material. Modelled by script to fit (the space, not the game's vertices).
- **E. Level edits at run time.** The passenger, her arm, the emitter, the rear seat and the cues move from the package into
  the mod. Each is its own research item; the cues and the rear seat already exist as UnrealScript we wrote (the logic ports,
  the package edit goes).

## 4. What ships, and Setup

- `BIOG_MEVR_Skycab.pcc` (name **[verify]** free): our meshes (static meshes from glTF through Legendary Explorer's importer, as
  `tools/cockpit/package` builds the Mako's `BIOG_MEVR_Cockpit.pcc`), our textures (the dash's bakes, the floor weave), and
  material instances over the game's own parent materials (no new shaders). Built on our machines; .NET never reaches a player.
- `SkycarCockpit.sky` with layers 0, 1 and 3 and a remodelled ring.
- Setup copies the package into ME2's `BioGame\CookedPCConsole` with a `PCConsoleTOC.bin` entry (as ME1's cockpit,
  `paths::kCockpitPackage`) and the `.sky` into `ASI`. No build, no recipe. The host's default (`core/SkycarCabin`,
  97e5f533: the driver's seat on once installed) is kept, its record pointing at our package instead of a rebuilt chase.
- **Taken out (2026-12-11, the owner: "start step 1")**: the players' build's three commits reverted whole (2859fcef the
  recipe, fdc6da10 `players-build`, 97e5f533 Setup's step): `Recipe.cs`, `ChaseBuild.cs`, `install/Skycar`, `core/SkycarCabin`,
  `tools/setup/FakeSkycar.cpp`, their tests, the csproj's players' publish and the nine licence texts only that build shipped.
  Nothing of it had reached main or a release. The host's default went back with it: the driver's seat is on only with
  `[Experimental] SkycarFirstPerson = 1` (so the point above about keeping `core/SkycarCabin` no longer holds; Setup will
  need its own record of our package, step 5). The players' build stays on the local branch
  `restore/skycab-rebuilt-chase-2026-12-11` as a restore point.

## 5. The order

1. **A alone**: the player's cutscene car on the taxi at run time, the taxi's mesh hidden, the game's materials. Checked in
   the chase by snapshot from the driver's eye against v021's lab package (the same shell, the same place).
2. **Our package with our parts** (B, D): the dash, the sleeve, the patch, the gauges, the inserts, the seal and piping, the
   floor mat and door cards; whole-section instances for glass and finishes. Snapshots against v022's.
3. **C** only where step 2's snapshots show the game's old faces.
4. **E**, one item at a time: Liara seated, her arm, the emitter, the rear seat, the cues.
5. **Setup and release**: the package and the `.sky` in MEVR Setup, the fake-game test, `package-release.ps1`.

## 5a. Step 1: the player's cutscene car on the taxi (`game/SkycarShell`, 2026-12-11)

**The restore point first** (the owner, 2026-12-11): `local-tools\lair-skycar-source\restore-point-2026-12-11-rebuilt-chase\`
holds the v022 chase package built over the Community Patch's stock one (46,525,568 bytes, all ten passes PASS), its inputs,
the v022 blend and export, the newest `.sky`, and what ME2 had installed then; its README says how to put it back. The code is
on the local branches `restore/skycab-rebuilt-chase-2026-12-11` (51d453d9) and `restore/skycab-dash-v022-2026-12-11` (b3eebc68).

**Where the cutscene car sits.** `mevr-skycar mesh-fit` compares pass 1's rebuilt `VEH_TXI_MDL` with the stock
`CIN_VEH_FlyingCar_World`: the lab's cabin is the cutscene car turned half a circle about Z, at (-6.448, -26.049, 62.744) units
in the taxi's component space (874 of 3,019 sampled vertices within 0.1 unit; the rest are the near-field's cuts and the
smoothed trim). This is the lab's `OFFSET` (-0.06574, 0.26040, 0.62530) m with Blender's y flipped, refined by about 2 mm. Both
meshes have zero `Origin` and `RotOrigin`; the taxi's `Chassis` bone is at (4.594, 0, 147.609) with no turn in its reference
pose. So the car rides the Chassis bone at (-11.042, -26.049, -84.865), yaw 32768.

**The module.** `game/SkycarShell` (LE2): while the player's pawn is `SFXVehicleHover_TaxiCab` in game mode 4 and the shell is
wanted (`[Experimental] SkycarShell = 1`, or `mevr skycarshell on|off|auto`), it spawns an `Engine.SkeletalMeshActorSpawnable`
(no physics, no collision) and gives its component the loaded `CIN_VEH_FlyingCar_World`. It then moves that component onto the
taxi's mesh at the Chassis bone (`SkeletalMeshComponent.AttachComponent`, CollarCap's pattern), lights it with the taxi's light
environment, and hides the taxi's own mesh (`PrimitiveComponent.SetHidden`). Off the taxi, or turned off: detached, the
carrier destroyed, the taxi's mesh shown again. `mevr skycarshell offset x y z` and `yaw u` move it for tuning. Its
ReflectCheck rows are in the LE2 section. Off by default: turning it on for players needs the owner's yes.

**Seen in the game, 2026-12-11** (the fake headset, the Community Patch's *stock* chase package installed for the run and the
owner's built one put back after it, hash-checked; `skycar-chase.ps1`, `[Experimental] SkycarFirstPerson = 1`, the shell turned
on and off by console; session `20261211-000953-113-LE2-skycab-shell`):
- Set up in one tick on each taxi. With no hands on the controls the chase respawned the taxi three times (`TaxiCab_0` to
  `_3`, one of them while the shell was off, so not caused by it). Each time it logged `removed (no taxi)` and set up again on
  the new one within 2 s. Turning it off showed the taxi's own mesh again. No warning or crash.
- From the driver's eye the cutscene car's dash, hub pocket and vents land where the taxi's were, at the same screen place.
  With the shell on, the street shows through the front instead of the taxi's dark glass, and the car's red bodywork shows past
  the left door. The lab's offset holds; no visible doubling of the two dashes.
- Not seen yet: the grips and display (no controllers in this run), Liara (her seat is a package edit, absent from the stock
  package: step 4), the shell under the seat camera's own motion at speed.

## 5b. Step 2: our own parts package (`BIOG_MEVR_Skycab.pcc`, 2026-12-11)

**The game's material, imported.** In the chase package `biog_apl_veh_ambient01_l.Master.Cinematice_Car_MASTER_MAT`
(`mevr-skycar material-graph`) has the parameters `Diffuse_Map`, `Normal_Map`, `Specular_Stack` (G = strength), `Mask_Stack`,
`Reflection_Map`, `CubeMap`, `VEH_ROV_ALL_Cube_Add_Value`, `Light Intensity`, `HeadLights`, `TailLights`; it is marked
`bUsedWithSkeletalMesh` and `bUsedWithLightEnvironments`. Its instances there include
`biog_apl_veh_ambient01_l.AsariCinematic.CIN_VEH_AsariCar_Static_MAT_2a` (the static car's interior). Our instances take that
one as `Parent` through an **import**: nothing of the game's is in our package, and the engine finds the parent in memory
because the chase level has loaded it.

**The flow** (all local, all game-derived files stay in `local-tools\lair-skycar-source\skycab-parts-v022\`):
1. `blender -b --factory-startup <Illium_Skycar_v022.blend> --python tools\cockpit\skycar\blender\export_taxi.py -- <out>
   --parts`: our 29 objects (no 'Cinematic Skycar', no `Original wheel - static center hub`, the game's 4,080 hub triangles),
   22,805 faces, 34,074 game vertices, in the taxi's component space, unskinned, as `parts.glb`, plus `nearfield\` (the dash's two
   bakes, the floor tile, finishes.json).
2. `mevr-skycar parts-build <parts.glb> <nearfield> <the stock chase .pcc> <out>\BIOG_MEVR_Skycab.pcc`: one
   `StaticMesh MEVR_Skycab_Parts` (38,012 vertices, 45,835 triangles, six sections), its textures, and one instance per slot
   (`MEVR_Skycar_Graphite`, the game interior's own look with the reflection halved; `_Satin`, `_Amber`, `_Leather`, `_Stitch`,
   uniform finishes as the interior pass made them; `_Dash`, the dash's bakes; `_Floor` when the export has floor faces). The
   stock package is only read, for the parent's parameter GUIDs. 774,684 bytes. Each section's extent is printed: the parts
   span x 135..269, y -101..83, z 112..213 in the taxi's space, the cabin's place.
3. The package goes into `BioGame\CookedPCConsole\` with an entry in `BioGame\PCConsoleTOC.bin` (the run used
   `cockpit-package toc --add ... --as BioGame\CookedPCConsole\BIOG_MEVR_Skycab.pcc`; Setup's `install/Toc` does the same).

**The mod.** `game/SkycarShell`, after the car is set up: `Object.DynamicLoadObject("BIOG_MEVR_Skycab.MEVR_Skycab_Parts",
StaticMesh)`, a second carrier `Engine.DynamicSMActor_Spawnable` (no physics, no collision), `SetStaticMesh`, its component
moved onto the taxi's Chassis bone at (-4.594, 0, -147.609) (the bone's reference position taken away), lit by the taxi's light
environment. A missing package is a warning; the car stays. `mevr skycarshell parts on|off` and `parts offset x y z`.

**Seen in the game, 2026-12-11** (session `20261211-093155-928-LE2-skycab-parts`; the stock chase package, our package and the
TOC entry installed for the run, all put back and hash-checked after): the package loads and the parts draw on the first set-up
and again after a respawn (`TaxiCab_0`, `_1`), lit, riding the chassis. From the driver's eye (`skycab-parts-runtime-v1.png`,
local): the leather hub sleeve with its stitching over the hub, the three gauge barrels in the gauge recess, the amber piping
along the dash's top edge, the console patch with its stitching. **The game's own dash still draws through ours**: its hub
surround and dash faces, which v022 had deleted from the game's mesh, now sit under or across our rebuilt dash, so our dash
shows as pale flat patches. That is step 3 (C): hide the game's triangles our parts replace (the hub surround's 7,859, the
console's 134, the gauge barrels', pockets' and dials' 170, the left door's leading edge), then judge the finishes.

## 5c. Step 3: the game's replaced triangles hidden at run time (`game/SkycarHide`, `plugin/IndexEdit`, 2026-12-11)

**Which triangles.** `mevr-skycar hide-list <v022 chase .pcc> <stock chase .pcc> <out.json> <tolerance> <pieces> <table.inc>`
(`tools/cockpit/skycar/HideList.cs`) maps each triangle of the stock `CIN_VEH_FlyingCar_World` (LOD 0, in index-buffer order)
into the lab's cabin frame ((-x, -y, z) + (-6.448, -26.049, 62.744)). A triangle is *gone* when v022's built
`MEVR_Skycar_Taxi` has no triangle with the same three corners (grid-merged at the tolerance). Gone triangles are grouped into
pieces by shared corners and printed with their extents. At 0.1 every triangle counted as gone, because the lab's round trip
moved the corners; 0.5 gives 653 gone in 13 pieces, and 2 gives 826. At 0.5:

| Piece | Triangles | Extent (taxi frame, +x forward) | What it is | Decision |
|---|---|---|---|---|
| 0 | 294 | x -1..276, y -110..-78 | the left door's trim, smoothed in v022 | kept (the game's trim stays until the owner decides, section 6) |
| 1 | 172 | x 197..339 | the dash's front surround | hidden |
| 2-4 | 48 each | x 238..253, y -16..2, z 149..164 | the old gauge barrels | hidden |
| 5-12 | small | x near -270 | the rear of the cabin | left |

The tool also lists the *restyled* triangles (numbered from 100): those v022 kept in shape but moved to one of our materials.
At 0.5 there are 5,722 of them in 6 pieces: the four seats (1,232 each), the cabin's panels (674) and floor faces (120). The
centre console's pedestal is in the panels' piece, so it is selected by a box instead (`box:x0/x1/y0/y1/z0/z1` among the pieces:
every stock triangle with its centre inside, taxi frame). The box was chosen offline: the v022 blend rendered from its
`Driver seat` camera with the candidate faces tinted, then deleted (`blend_box*.py`, scratch). x 150..270, y -30..20,
z 70..145 takes both of the pedestal's fins and its column and nothing else; y -24..12 lost the right fin; a wider box cut
into the seats.

The table it writes (`src/game/SkycarHideTable.inc`) holds triangle numbers, the mesh's triangle count, the index size and an
FNV-1a 64 hash of the index buffer's bytes: identifiers only, nothing of the mesh. The selection is
`1,2,3,4,box:150/270/-30/20/70/145`: 640 of 9,946 triangles in 61 ranges (316 from the pieces, the box's 361 overlapping them).

**Finding the engine's buffer.** The first route walked from `SkeletalMesh.LODModels[0]` through pointers to an
`ID3D11Buffer` of the mesh's index size. Four runs found nothing:
- The engine keeps no CPU copy of the indices: no array of 29,838 entries.
- No D3D11 object is reachable from the LOD model within four pointers (up to 873 objects searched).
- The LOD model holds inline render resources (exe vtables, at +0x68 and +0xC8) with links to more of the same, and the exe
  has no RTTI names for them.

The route that works: the host hooks `ID3D11Device::CreateBuffer` (MinHook, installed at the first Present, before any level
loads). For each watch the mod registers (a byte width and the hash of the initial bytes), it keeps the newest index buffer
created with those bytes, AddRef'd, plus a copy of those bytes as the original. The car's buffer is 59,676 bytes of 16-bit
indices, `D3D11_USAGE_DEFAULT`, hash 0xE4586EB989DBD608. It is created when the chase level loads.

**Editing it** (HostServices v53, `findIndexBuffer` and `editIndexBuffer`): the mod asks the host to watch on its first tick.
When the shell sets up with parts on, the mod finds the buffer and queues an edit with its triangle list. The host does the edit
on the render thread at the start of its next Present (`MevrSeams::PerfPresentBegin`; the device is single-threaded): the
original with each listed triangle collapsed to its first corner, written with `UpdateSubresource` (`Map` with `WRITE_DISCARD`
for a dynamic buffer). When the shell drops (the chase's cutscenes draw the same mesh) and at unload, an edit with no triangles
writes the original back. A buffer the host didn't watch is read back once through a staging copy. Console:
`mevr skycarshell hide on|off|probe`.

**Seen in the game, 2026-12-11** (session `20261211-102119-425-LE2-skycab-hide`; the stock chase package, our package and the TOC
entry installed for the run, all put back and hash-checked after):
- The host met the watched buffer 5 s after the watch began (the chase level's load).
- The mod hid 316 triangles at set-up, put them back on `hide off`, and hid them again on the respawned `TaxiCab_1`.
- From the driver's eye (`skycab-hide-runtime-v1.png`, local; the hide-off frame landed on a cutscene, so the step 2 frame is
  the before), the game's dash surround and old gauge barrels are gone. Our dash, its hub sleeve and stitching, and the gauge
  recess with its barrels now draw whole instead of as pale patches.
- Still the game's then: the centre pedestal under the dash (dark facets at the bottom of the frame) and the left door's trim
  (kept).

**The pedestal added, 2026-12-11** (the owner: "hide the pedestal"; session `20261211-110257-950-LE2-skycab-hide`, shorter
waits so the three frames all landed in gameplay): 640 triangles hidden, put back and hidden again. Hide off against hide on at
one pose (`skycab-hide-runtime-v2.png`, local): the game's dash surround, old gauges and pedestal facets are gone; our dash, hub
sleeve, gauges and console column draw on their own. **Taken back** (5e): the stock car has no floor under the pedestal, so
hiding it opened the floor to the street; the table now holds only what our parts stand in for.

## 5d. Step 4: the level edits at run time (`game/SkycarPassenger`, 2026-12-11)

v022 made every passenger item by editing the chase package (`tools/cockpit/skycar`: `passenger-chassis-build`,
`carcontrol-build`, `rear-seat-build`, `liara-cue-build`). What each took, and where it can come from at run time:

| Item | v022's source | Loaded during the chase? | Run-time route |
|---|---|---|---|
| Liara's body, head, headgear and materials | the chase's own exports (`BIOG_ASA_ARM_LIAa_R.LGTa.ASA_ARM_LGTa_MDL`, `BIOG_ASA_HED_PROLiaraSB_R.Liara.ASA_HED_PROBASE_MDL`, `BIOG_ASA_HGR_LIA_R.LGTa.ASA_HGR_LGTa_MDL`) | yes: her pawn `SFXPawn_Liara_0` is live through the chase (the conversation's owner, game/SkycarSeat) | copied from her pawn: each component's mesh and materials onto a spawned carrier, attached to the taxi's Chassis |
| Her seated motion (900 frames) | `BioD_Exp1Lvl1_710Cutscene2_LOC_INT` (export 132), the cutscene before the chase | no | our own clip: ARDY, retargeted to her skeleton (`seat-passenger-liara`), written by `engine/SeatPose` |
| Her arm reaching the console (three bones of that clip changed) | the same clip | no | the owner's call (section 6): IK on top of the seated clip, or a generated reach |
| The console's emitter `BioVFX_Env_EXP1_Lvl2.Particles.CarControl_emitter` | `BioD_Exp1Lvl1_710Cutscene2` | no (the chase holds `BioVFX_Env_EXP1_Lvl2.Particles` but not this system) | our own: a glow in our package (a material instance over a game parent) or the host's, not the game's emitter |
| The rear squadmate's look | the squad's appearance packages (`BioH_*`), by `DynamicLoadObject` | loadable at run time | the same copy as Liara's, from the live squadmate or the loaded appearance |
| The rear squadmate's motion `DP_Shuttle_Rear_Right` | the cutscene package | no | our own seated clip, retargeted per body |
| Liara's cues (`MEVRSkycarLiaraCues.uc`: a pose blended in while the chase conversation plays) | our script, compiled into the package | - | the same rule in the mod (C++), on `BioWorldInfo`'s conversation |

**The shared parts.** The seated writer of the Hammerhead's crew (game/FirewalkerCrewPose: a clip's local rotations on the
mapped bones, the Pelvis moved onto an anchor) is now `engine/SeatPose`, used by both, not copied. The clip loader is
`anim_driver::LoadClipFile`. The passenger is made by game/SkycarShell with the cabin and dropped with it (cutscenes, another
taxi, the shell off); `mevr skycarshell passenger [on|off|status|at x y z|yaw u|clip <name>]`.

**Item 1, Liara seated.**
- Her clip: `ardy-clip.py generate --name seat-passenger --seed 23 --duration 8 --prompt "a woman sits still on a chair with
  her hands resting on her thighs, looking ahead"` (hip sway 0.1 cm: a still seat), `skeleton --game LE2 --package
  <DLC_EXP_Part01>\BioD_Exp1Lvl2_100Carchase.pcc --mesh ASA_ARM_LGTa_MDL` (110 bones), `retarget --name seat-passenger
  --clip-name seat-passenger-liara --skeleton ASA_ARM_LGTa_MDL --loop none` (worst direction error 0.00 degrees; thighs
  level, knees at a right angle, hands on the thighs).
- The seat: the cutscene car's four seats are one seat moved (the hide list's restyled pieces 100-103, the same 83 x 63 x 85
  box). The rear-right seat's registered hip (v022's `rear-registration.json`, `hipNativeCm` 63.78, 40.16, 124.17, its
  Pelvis joint, 34 cm ahead of the seat's back) moved 111.37 forward is the front-right seat's: (175.15, 40.16, 124.17) in the
  taxi's component space, (170.56, 40.16, -23.44) on the Chassis bone. Facing +X with the clip.
- Seen in the chase on the fake headset, 2026-12-11, three runs (sessions `...-111646-274`, `...-112717-678`,
  `...-113041-217-LE2-skycab-pass`; the stock chase package, our package and TOC entry for each run, put back and hash-checked
  after; the head turned by `make-look-recording.py --yaw 40|60|70 --pitch -10..-35` replays):
  1. She is made from `SFXPawn_Liara_0` (body and head; her pawn has no separate headgear component), lit by the taxi's light
     environment, posed on every frame (21 of 110 bones from the clip). Facing ahead, in the right seat. But: 15 cm forward
     on the cushion, her shins through the floor (the clip's chair legs, 90 degrees at the knee), and her head gone at 70
     degrees right, 15 down (both eyes).
  2. The head: a carrier's components have no physics asset, so their boxes are their standing reference pose's; the head's
     sits a metre above her seated head and left the view looking down past it. `engine/BodyBounds` gained a second set of
     slots (`PadOther`, an owner each: the player's `Pad` is rewritten every tick by game/ArmIk); her parts' boxes grow by 120 on
     every side. Head drawn in every frame since. Seat moved back to 158 (taxi space): against the seat's back.
  3. The legs: ARDY gave chair legs for every seated prompt (four more tries: "in a low sports car seat with her legs stretched
     out" sat her on the ground with a hips scale of 10-13, unusable; "in a car seat ... as a passenger" and "relaxed in an
     armchair, legs extended" gave the same 90-degree knees). So the clip keeps the upper body and the legs go to the
     footwell's floor by IK in the shared writer (`seat_pose::Floor`: `ik::FindLegChain`, then `ik::PoseArm`). The footwell's
     floor is 95-99 in the taxi's space (the v022 blend's upward faces at x 240-300), the cushion's top 112-113, her hip 124:
     a sports car's low seat. `ik::seated_body::SeatedLeg`'s low-seat shape (the shin straight down, the knee folded up) put
     her knees at her chest; an ankle 72 ahead of the hip (`Floor::ankleAhead`) reaches into the footwell with the knee near
     120 degrees. 55 folds the knees high, 88 straightens the legs into the dash (`mevr skycarshell passenger feet <ahead>`).

## 5e. The game's cabin kept: the hide cut to what our parts stand in for (2026-12-11)

**Why.** The owner reported seeing through the skycab's floor. The pedestal box (5c) hid the centre console's pedestal, and the
stock car has no floor under it: an opening at x 151.5..221.6, y -27.1..13.0, z 94.5 (taxi frame) showed the city. The owner's
direction after it (2026-12-11): keep the game's cabin, ship only our own parts and the run-time edits, and hide no more than
our parts need. The players' build went first (section 4, "Taken out").

**The rule.** `hide-list ... "1,2,3,4,near:5@BIOG_MEVR_Skycab.pcc"`: the dash's front surround and the three old gauge barrels
(the pieces our dash and gauges are built in place of), and of those only the triangles our parts stand in for: all three
corners and the centre within 5 units of our `MEVR_Skycab_Parts` (read from our own package). No box: the pedestal and the rest
of the game's cabin draw again. 294 of 9,946 triangles in 12 ranges (640 before: 316 from the pieces and the box's 324 more).
Of the pieces' 316, 22 are not ours to stand in for, and stay (by their centres): 11 along the dash's end at the driver's
door (x 218..289, y -96..-69, z 113..169), 4 at its passenger end (y 62..79) and 7 of the lower dash beside the console column
(y -27..13, z 106..122). Hiding them had opened notches to the outside at the door end of the dash.

**How it was judged offline.** `hide-list`'s last argument writes the stock mesh in the taxi frame with the hidden triangles in
their own group (local only). In Blender (`--factory-startup`, scratch scripts): its faces reversed (UE3 winds front faces
clockwise), our `parts.glb` scaled to units with y the other way round, a red sky, the camera at the v022 blend's `Driver seat`
(157.8, -55.0, 190.0), eight directions (ahead, down, the console, the door, the passenger side, behind). The render is mirrored
(Blender is right-handed, the taxi frame left-handed): flip it before reading left and right. With the pieces' 316: red notches
at the door end of the dash. With the 294: none, except a hairline along the dash's top at the door that is there with nothing
hidden too (the stock car's own seam in its reference pose; step 3's leak check owns it). The floor is closed (the pedestal
is back). Our console column, its leather patch and both vents sit on the game's pedestal; no game face shows through them.

**Seen in the game, 2026-12-11** (session `20261211-161731-261-LE2-skycab-step2`; the stock chase package, v022's parts package
and its TOC entry installed for the run, all put back and hash-checked after, 0 differences): the mod hid 294 of 9,946
triangles. Seven head directions by replayed look recordings (ahead; down 70; right 40 down 45 over the console; left 70 and
left 45 down 45 at the door; right 70; right 100 at the passenger). The floor between the seats is whole: the game's pedestal,
its fins and the tunnel draw again under our console column, and no city shows through anywhere. The door and its trim are the
game's. Still to judge (step 4): our dash's finish reflects the city strongly, and the amber piping and the red strip on the
dash are v022's finishes, not the game's material.

## 5f. The leak check: every view from every seat (2026-12-11)

**The rule.** A hide table may open no hole the game's car does not have. `mevr-skycar leak-check` (`LeakCheck.cs`) casts 8,192
directions (a Fibonacci sphere) from 27 heads round each seat's eye (a 3x3x3 grid, 12 units each way; eyes: the driver
(157.8, -55, 190), the front passenger (157.8, 40.5, 190), the rear seats (46.8, -55 / 40.5, 190)) through two scenes: the
game's car alone, and the game's car with the table's triangles hidden plus our `MEVR_Skycab_Parts`. Faces are one-sided as in
the game (front faces wind clockwise; the back of one of ours passes a ray); the glass (the `_MAT_3` section, 215 triangles)
counts as closed from either side. A ray that escapes with ours but meets the game's car alone is a hole of ours; one that
escapes both is the game's own (driver 44, front passenger 22, rear right 4: the driver's door window, an opening without glass,
and the canopy's seams). A head that sees out of the game's car alone in more than 1 ray of 20 is outside the cabin (the canopy
curves in over the driver's outer side: two of the driver's 27 heads) and is named, not counted. `hide-list` runs the same check
before it writes the table and writes none when it fails.

**What it found.** v022's parts with the 294-triangle table of 5e: 140 rays, all through 12 hidden triangles of the dash's
surround (driver 23, front passenger 97, rear left 5, rear right 15). Our dash's open edges stop 0.3 to 4.8 cm short of the
game's kept faces: along the far top edge under the windscreen, at both ends where the dash meets the doors' trim, behind the
gauges, and at the passenger end, where the hidden surround (4798 to 4806) met the end piece along y = 78. Keeping the leaking
triangles instead closed the holes (282, then 288 triangles) but drew the game's dash over the passenger end of ours: rejected,
and hide-list fails rather than keeping.

**The fix, in our parts** (`export_taxi.py --parts`, `dash_skirt`): the dash's outline (its longest open loop) is carried on
6 cm in the plane of its own faces along its upper part (taxi z over 135); its two ends (|y| over 60) go straight out toward
their door, two-sided because the ends curl (9 cm at the passenger end, 5 cm at the driver's: the shortest that close the
holes, 2 cm left 15 rays); the hub's and the gauges' openings get walls 6 cm deep behind the dash's face; and the passenger recess's 14-face back
panel (`Passenger recess | route preview`, until now skipped with the screens) is kept as a plain panel (first in the
Graphite slot, which put a red scrap of the game's texture atlas on the dash: in the dash's polymer since 5g). Each new face
takes its neighbour's material and UVs. Tried and dropped: carrying the outline to the game's nearest face (the nearest is the
hidden surround itself), and the ends in their own plane (the curl points them back into the cabin). Parts v027: 47,284
triangles; leak check PASS on all four seats; `hide-list` with v027 writes the same 294-triangle table as 5e, byte for byte.

**Seen offline**: Blender from the driver's and the passenger's eyes (5e's method), v022 against v027: the red slivers at the
passenger end and along the top are gone; the far top edge sits a little higher in front of the cowl, where the game's surround
used to meet it. The fin at the driver's end is our dash's own (v022 has it).

**Seen in the game, 2026-12-11** (session `20261211-164938-286-LE2-skycab-step3`; the stock chase package, v027's parts package
and its TOC entry installed for the run, all put back and hash-checked after, 0 differences): 294 of 9,946 triangles hidden,
again after the level made the taxi anew (hides 4, shows 3). The same seven head directions as 5e: no city through the dash,
its ends or the floor; the dash's far top edge runs a narrow band past the amber piping into the cowl, as the game's surround
did.

## 5g. The console's base and the finishes (step 4, 2026-12-11)

**The owner, 2026-12-11** (after step 3's snapshots): "a pretty sharp cutoff from the nicer new materials to the shiny gloss
ones" where our console column meets the floor, and a seam where it goes into the footwell.

**Why it showed.** v022 had painted the game's own tunnel and console base with our polymer (`nearfield.py` step 'lower').
Since 5e keeps the game's cabin, those faces are the game's glossy body again from our column's foot back. The game's tunnel
runs between the front seats from the rear seats' block (x 100, top z 121) to the column (x 196, top z 125), centred at y -8,
its top flat at z 109 to x 156 and rising forward; beside our column (x 200..226) its shoulders stand up to z 113 at y -25 and
+11, outside our narrower column: the seam in the footwell.

**Tried and dropped: a cover of ours over the tunnel** (commit 4e7031c9, taken out in the next): a superellipse across y fitted
round the game's tunnel from x 102 to 226, in the dash's polymer. In the game it read as a wide padded wrap round the old
console that follows neither our column's contour nor the game console's flat top and straight sides. The owner (2026-12-11):
"What I expected was that the old materials would just be changed out for our new ones. The idea being it just looks as if our
center console just was the default object in question, not just tacking on a naive wrap around the old system." So the
game's own faces keep their shape and take our material, as v022 did in its package: at run time that is route C's second half
(section 3), the faces v022 re-materialled moved into a section of their own with an instance of ours, since the game draws its
whole interior as one section (`MAT_2a`) and a swap of that changes seats, doors and floor too.

**The finishes.** The dash's lip piping leaves v022's amber for the satin finish (the dome lamp's lens keeps its amber: it is a
lamp). Our own finishes (Dash, Floor, Satin, Leather, Stitch, Amber) take a black `Reflection_Map`: with the cube's add term at
0 they still had the parent's reflection map, and the city streaked across our dash in the game. Graphite (the bezels, the
inserts, the gauge barrels, the vents' insets) keeps the game interior's own look. Not ours: the red bar left of the gauges
in step 2's snapshots is the game's HUD ("Target Acquired"). The glass is not in front of the dash (the leak check's glass
triangles below z 185 are the driver's door window and the windscreen past the dash's far edge).

Parts v029 (the finishes, and the cover since taken out): leak check PASS on all four seats; `hide-list` writes the same
294-triangle table. In the game (session `20261211-174925-392-LE2-skycab-step4`, the seven views of 5f): 294 of 9,946 hidden;
the dash shows no city streaks, the piping no amber, the red scrap is gone. Restored with 0 differences, the game's TOC and
chase package put back and verified.

**The route built: the game's console in our material** (HostServices v54; `game/SkycarRestyle`, `plugin/IndexEdit`,
`mevr-skycar restyle-list` and `parts-build --restyle`, tools/cockpit/skycar/README.md).
1. The faces: v022's polymer faces of the console (`polymer_pieces_json.py` on the v022 blend, local), three connected pieces:
   the tunnel between the seats (60 faces), the console's base forward of the column into the footwell (43), and a piece at
   y -31..-24 (38 small faces). `restyle-list` matches their corners to the stock car's triangles (0.5 units) and writes
   `src/game/SkycarRestyleTable.inc`: triangle numbers, and the size and FNV-1a hash of the car's skinned vertex buffer
   (9,056 x 32 bytes, FGPUSkinVertexFloat16Uvs: tangents, bones, weights, the position's floats at byte 16, half UVs).
2. Our package: `parts-build --restyle` appends a section in the dash's instance on its plain patch, one placeholder per
   listed triangle (three corners on one integer point, so it draws nothing until filled; tangents marked 11 22 33 44 / 55 66
   77 88). No game geometry ships.
3. In the game: the host keeps the car's vertex and index buffers' creation bytes (`copyVertexBuffer`). The mod turns each
   listed triangle's corners into the taxi frame ((-x, -y, z) + offset; tangents' x and y negated), smooths the normals over the
   listed faces (area-weighted, within 60 degrees, turned to the side the car's own normals give), and arms two fills
   (`armVertexFill`): when our package's position and tangent buffers are created, the placeholder records are written with
   them. Once both fills were done (`vertexFillsDone`), `game/SkycarHide` hides the car's own copies with the hide table's.
   An older host, another car or another package: nothing armed or filled, the game's faces stay.
4. Offline, `leak-check` does the same fill and judges with the originals hidden (PASS on every seat).

Judged in the game (sessions `20261211-181545-338-...-step4c` to `-183501-...-step4f`, the seven views, all restored with 0
differences): the tunnel and the base draw in the dash's polymer with the game's own contour, continuous with our column; no
gloss cutoff. Two faults found and fixed: (a) the car's normals are split at hard edges its gloss hid; in our matte material
each split was a lit facet (a two-tone stripe down the tunnel's top): the smoothing removed it. (b) A light sliver at the driver
seat's inner bolster, beside the column's foot: the third piece (y -31..-24) is the seat's inner side, not the console's;
dropping it removed the sliver (and the 3 faces 748-750 were not it). The table: 91 triangles, the tunnel and the base.

**The gauges' Graphite.** Graphite (the gauge barrels, the inserts, the vents' insets) was an instance of the game's master with
no textures of its own, so it sampled the game's texture atlas through our UVs: noise on the gauges (the owner, 2026-12-11).
Now one of our finishes (dark graphite, sRGB 40 42 46).

## 6. Open questions for the owner

- The dash's shape: rebuild it from our own curves fitted to the space (it will look the same to the eye, built from our
  numbers), or leave its profile as sampled? (Sampled from the game's dash, it is arguably theirs.)
- The door trim: keep the game's faceted trim, or a trim of our own modelled to fit?
- Liara's arm: our own motion (IK reaching the console, or a generated clip) in place of her edited clip?

## 7. Convertible v022 integration study, 2026-12-11

The editable convertible glass scene supplies the rebuilt dashboard, its UVs and bakes, instrument details,
leather console inset and stitching. The new door cards, pulls and sills are generated from dimensions.
The fixed hub insert uses the same eye as the new annular overlay mesh. The v3 overlay retains its authored
grips, gauge artwork and trim layers. The lab shell is excluded. In the chase, the locally loaded cinematic
vehicle supplies its shell, glass, seats and lower tunnel. This does not reproduce the convertible roof cut.

The parts builder sets the black reflection input and linear specular values 0.022 for the dash and restyled
tunnel, 0.025 for graphite, 0.035 for leather and 0.085 for satin. These are material instance parameters on
the existing game shader. Blender previews approximate them and do not evaluate the runtime lighting.

The v022 test package read back with 42,990 vertices and 49,322 triangles including the 91 tunnel placeholders.
The stock Lair leak check found no new holes across 106 eye positions with 8192 rays each. The original shell
still had 70 open rays across those positions. The test does not measure collisions or frame time.

Setup stages only the prebuilt pair. A first disposable test left both files and the TOC entry after loss of the
install record. Adopting them when the package is present fixed the lost-record case. The full trilogy fixture
and an LE2 fixture with the fixed hub passed. The isolated installer test never launches the game.
HostServices v55 registers the exact taxi pawn after the shell and parts are both attached. Overlay registration
in motion, legacy chase compatibility, lighting, door overlap and seated passenger behaviour still need a live run.
The locally generated passenger pose is a separate development dependency outside the two-file payload.

Release holds are the dash and texture provenance review, overlay layer review, the passenger dependency,
and stereo chase acceptance. See the cockpit tool README for the development build and packaging commands.

## 8. Passenger portability and v022 provenance review, 2026-12-11

This section supersedes the two-file staging instructions and motion dependency in section 7.
The third candidate remains private pending live validation. The 2026-12-11 owner decision on fitted cockpit profiles supersedes the earlier profile rebuild requirement. No exterior model, campaign package, facial data, audio, game shader binary,
character mesh or source skeleton belongs in the installer. The package imports its vehicle material parent from
the local game. The console base uses runtime fills from 91 local triangles. The player still needs the Lair content.

| Component | Evidence | Decision |
|---|---|---|
| Body, seats, glazing, floor and lower tunnel | parts export excludes Cinematic Skycar. Readback has only Graphite, Satin, Leather, Stitch and Dash finishes | Resolve from the player's game |
| Door interiors and hub | door_cards.py builds both sides from dimensions. blender/hub_insert.py turns the sleeve insert from a procedural profile | Include |
| Three seated bezels | The lab geometry_detail.py sorted 16 original dial edge points. The new exporter omits all three and generates 32-sided rings about the authored cylinder axes | Include new rings only |
| Console inset, stitching, vents, instruments, seals and lighting | nearfield.py builds the patch, stitches, cylinders, housing and seals. Lab refine_inserts.py generates vents and blades. refine_cockpit.py builds the triangular inserts and display outlines from control curves. The lighting scripts generate the lamp and halo ribbons | Authored additions, fitted against the vehicle. Recheck fit after any dash replacement |
| Dash surface | nearfield.py step_dash samples passenger-side cross sections with a BVH and mirrors them. The source triangles are absent from the export but the sampled shape remains | Retain the authored v022 surface under the 2026-12-11 owner exception for Skycab and Hammerhead cockpit profiles. Keep the source record and check the fit in stereo |
| Trim and bakes | The convertible master has only UVMap on Dash, no Trim UV. The sole image node in that graphite material is Dash_Groove_Normal. The inspected 2048 by 1024 diffuse has maximum channel 55. The optional stock white mask was removed from DEFAULT_STEPS | The legacy white-mask path is absent. Keep the existing UVs and bakes |
| Overlay geometry | Original grips are the owner's Tripo asset per the owner decisions. Legacy fit_dash_displays.py clipped the game mesh and the old ring contained game faces. hub_mesh.py now discards both layers and builds a 320-triangle flight panel and 160-triangle annulus. The remaining trim, lamp and halos are procedural lab additions | Retain attribution records for the supplied grip model. Check alignment of the new projection in stereo |
| Overlay pictures | Regenerated flight-display.ps1 and hub-ring.py over v3. Rebuilding the previous overlay with these two regenerated pictures gave the identical SHA-256. Grip image is inherited from the owner-supplied wheel pipeline | Keep the three pictures, no imported hub logo or cutscene menu |
| Portable seated motion | Local retarget metadata identifies ARDY-Core-RP-20FPS-Horizon40, seed 23, an eight-second generic chair take. The compact take is generated output, no model weights. [NVIDIA Open Model Agreement](https://www.nvidia.com/en-us/agreements/enterprise-software/nvidia-open-model-agreement/) distinguishes outputs from model ownership | Only 21 animated local rotation tracks and timing. No local skeleton hierarchy, rest tracks, reference positions, paths, prompt or per-frame root travel. This covers the seated background motion only |

The original development take is 1,518,530 bytes. The portable take is 282,578 bytes. All 3,360 mapped
quaternions matched exactly. SeatPose supplies the pelvis anchor. The C++ clip reader loaded the new file with
the motion search path pointed at an absent folder. Its ordinary first-to-last sample interval is 7.95 seconds.
The default passenger path is relative to the game's ASI folder. Only developer overrides use the motion library.

The final PCC read back with 43,858 vertices and 49,802 triangles. Four-seat leak check passed. The overlay has
14,620 triangles. Setup copied all three files with matching hashes, restored deleted motion and controls,
repaired the TOC and passed byte-for-byte removal on the disposable LE2 install. The trilogy fixture also
passed before the final bezel and panel replacements. These checks do not establish animation playback,
grip registration, lip sync or headset comfort. No live game requests were used during this review.

Candidate SHA-256 values for identifying the reviewed files, not a release approval (PCC builds mint new GUIDs).

| File | SHA-256 |
|---|---|
| BIOG_MEVR_Skycab.pcc | A0F60EED2AFE2D019B8CE6A114A98521F1AB2095CB7621CF6683507CF534366B |
| SkycarCockpit.sky | 92BD24E884911C6F8566E4F8253449576FF5CE2434E7CF3223A404448969CDC1 |
| SkycarPassenger.mevrclip.json | C272E268A93DF53E17BB073D6195C10F34B2BB50752BBAA05D0CEBE714A8E214 |

### 9. Passenger keyboard and lens check, 2026-12-11

The stock chase lacks the cutscene CarControl emitter (section 5). The host adds two amber planes to the loaded overlay in memory. No extra file, edited mission or cinematic shader ships. The panel remains visible between reaches. The four contact times from the old passenger take drive key highlights and a right-arm IK overlay on the portable seated loop. See `core/vr/SkycarKeyboard.hpp` for the positions in centimetres relative to the passenger pelvis and the shared 30 s clock. Keep the driver eye and passenger anchor in `SkycarControls.cpp` in sync with the fitted seats.

Protected LE2 run, stock Community Patch chase, simulated headset. Both eyes at 21:25:06.704 show the right hand over the keyboard. At 21:25:10.693 the arm is back at rest. Right arm bound, index bone 91. These stills establish the reach and return. Exact fingertip contact, dialogue synchronization and physical headset comfort remain unchecked. The panel uses original MEVR graphics and the taps use the old timing with the new seated pose.

Ported the VR lens path from 4aaf3e81. In the chase, `mevr lens status` reported depth of field and bloom off in two settings without an override. The original world values were 0.1 near, 0.3 far and 0.2 bloom. Tone mapping remains enabled. The player build passed all 30 selected tests. Runtime captures used the development build. The test restored the external packages and TOCs and the session verifier reported zero differences.

### 10. Cinematic passenger comparison, 2026-12-11

The private passenger build keeps the v022 overlay and the original mission taxi. It imports the old CarControl emitter
and the seated sequence from the local cutscene, then applies the old orange shader and the three right-arm track
adjustments. The 30-second cycle has four taps. At 21:44:53.504 the passenger-side view shows both hands, with
the left hand at the lower controls. At 21:55:21.057 Legion sits in the rear-right seat after allowing for the
larger root-to-hip distance on his skeleton. These are simulated-headset LE2 captures with a modified chase package.

The host now tells the overlay when the cinematic passenger and emitter are present. Keep host and mod together at
API 56. The overlay omits its substitute keyboard when the emitter is present. The private recipe is a developer
round-trip check only. The cinematic package, recipe and builder are excluded from Setup. On an ordinary installation
the front passenger still uses the portable clip, procedural reach and MEVR keyboard from section 9.

For the stock rear seat, observe the selected non-Liara pawn on foot. On the test route its body and component
references expired within 110 ms, before possession of the taxi. Keep the exact BioH outfit and pawn path scoped
to that world. Do not infer that seeing the selected name in the log means there is a visible seated body.

The stock reload-by-path test failed for Miranda and Legion. The working route gives detached skeletal components
the selected meshes and materials before BioH unloads, then hands them to the taxi carriers and releases the temporary
actors. The simulated headset showed Miranda in both eyes at 22:09:54.011, including the translucent breather,
and Legion at 22:10:34.414. Miranda used the enhanced body and hair installed on this machine. The headgear was
the game mesh HMF_HGR_LGTa_MDL. At 22:12:54.603 the extra ankle reach (72 cm) lowered her knees. A thin amber
line crossed the neck in that rear view. Check overlay depth separately. Retest Legion with the longer reach,
other squad members and mission restarts that skip party selection before claiming full coverage.

The combined private run at 22:15:17.731 and 22:15:30.788 retained the head and mask in both eyes and showed
both hands at CarControl. The host registered two front and four rear components for expanded bounds.
The thin amber line also appears here. External packages and TOCs verified after restoration, zero session differences.

### 11. Reading the cinematic assets during the stock chase, 2026-12-11

This supersedes the runtime limitation in sections 8–10. SkycarPassenger uses the engine loader on the game
thread. The exterior is resident. The two cinematic exports initially returned null. Opening
`BioD_Exp1Lvl1_710Cutscene2.TheWorld` with DynamicLoadObject made forced exports available by their original
names. The test at 22:22:26 took about 180 ms to open the donor. The player stays in BioP_Exp1Lvl2. Do not add
the donor to the streaming level list, run its Kismet, replace the chase PCC or install a package builder.
The loader tries the active language first and can request the INT localization when the sequence is missing.

* The world emitter pool attaches `BioVFX_Env_EXP1_Lvl2.Particles.CarControl_emitter` to the taxi's Chassis.
  The overlay hides its substitute keyboard only while the expected template is bound. The stock shader has
  pink and orange elements. The private build's amber shader edit is absent.
* Read `BIOG_HMM_FC_A.HMM_FC_Custom_DP_Shuttle_Front_Right` through the engine's reflected arrays. The installed
  loop has 100 frames at 30 fps and 110 rotation tracks. Variable keys have a 24-byte header, BioFixed48 rotation
  records and a four-byte-aligned frame table. Single keys hold XYZ floats. The decoded loop repeats the first
  frame at the end for the clip sampler. The passenger uses the local skeleton translations and the v022 pelvis
  anchor. Her four taps are MEVR IK over the original seated loop. The conversation pawn stays under game control.
* The 22:27:45.148 test showed a twisted torso with the unconverted rotations. Conjugating child rotations
  restored the pose at 22:30:48.464 but she faced backward. The old passenger actor's 32768 yaw goes on the
  God root. At 22:33:36.775 she faced the keyboard with both hands visible in both eyes. The compiled SDK
  represents the native stream with a 16-byte header plus four bytes of padding. Reflection reports 20 bytes.
  The particle template field follows the LE2 eight-byte correction described in the omni-tool notes.
* Both reads use the player's installed game. A missing emitter or incompatible sequence keeps the portable
  pair. Keep the installed seat clip for that fallback and the rear passenger. The developer command
  `mevr skycarshell passenger source portable` forces that path. Use `source auto` to switch back.
  The decoded clip is local to the process. No extracted animation, particle shader or game package belongs
  in the release. The three Skycab installer inputs stay unchanged.

At 22:36:46.147 the standard Community Patch chase used DP_Shuttle_Front_Right (110/110 tracks) and
CarControl. At 22:37:00.194 the forced portable path showed 21 tracks and one portable keyboard. Both eyes
were inspected with a simulated headset. The run used an English install. Other languages, physical headset
tracking and a complete mission playthrough remain unchecked.

### 12. Runtime amber CarControl, 2026-12-11

The LE2 host now applies the old two emissive RGB changes during the chase. The Skycab option must be installed.
At D3D11 shader creation, SkycarControls checks the full program length and fingerprint before making a second
pixel shader from the original in memory. The replacement DXBC digest is specific to those six floats and the
matching input. Changing the tint requires regenerating the digest locally. The original owns the variant through
a private interface. The binding hook requests it only when the cinematic menu flag is set. Unknown bytecode,
a missing variant or a failed hook leaves the original shader in use. No shader file or modified PCC ships.

The 22:42:35.868 host log confirmed creation and binding. The simulated-headset captures at 22:42:50.918 show
the orange display in both eyes with the same passenger-side pose used for the 22:36:46.147 stock comparison.
The game used the Community Patch chase and the installed DLC emitter. External package hashes and TOCs matched
after restoration. A different game shader revision or a graphics mod replacing that shader needs a separate check.

### 13. Headset chase and exit, 2026-12-11

On the real headset at 22:49:01 the log reported four Miranda components including helmet. The first taxi went
away at 22:49:27.668. From 22:51:11.501 the original BioH pawn path no longer loaded, even after the next
possession. Initial selection alone does not establish visibility throughout the mission. Preserve the detached
appearance components for the lifetime of that world so the next taxi can copy them without reloading the pawn.

At 22:54:14.259 the passenger was removed. The game thread entered Actor.Destroy and SkeletalMeshActor.Destroyed
on SkeletalMeshActorSpawnable_19 and faulted in MassEffect2.exe+0x6A6854 writing 0x32C. The first-chance
and unhandled records agree. Windows events 1000 and 1001 followed. This was before the camera alignment and
steering compensation build. We do not have matching symbols for that rebuilt ASI or evidence identifying which
component was null. Avoid explicitly destroying the borrowed skeletal carriers. Detach and reuse the same slots
within the same world, leaving their lifetime to the level. The static parts use a separate actor class.

The recorded driver prediction varied between 167 and 215 cm at 150 m/s. The next build corrects the driver's
transform at Camera.UpdateCamera and retains the previous lead if updates are unavailable. The hand-held wheel
sends 72% RX at half lock while the projection stays at 45 degrees. Verify the actual yaw rate and seat in the
headset. The engine stick curve has not been measured. Recheck natural loss of the taxi, retry and the full
transition to the next scene separately from turning the shell off and on in a stationary taxi.

Protected simulated-headset regression run, 22:59:31–23:00:11. Five successful seat assignments with four
parts including helmet, two explicit shell resets and two game-driven taxi losses and returns. No reload failures.
Both eyes at 23:00:05.367 showed Miranda on the rear-right cushion. The camera callback fired. This route did
not reach the mission ending. The restore verifier reported zero differences.

### 14. Glass and hand contact, 2026-12-11

The player car uses slot 2, CIN_VEH_AsariCar_Skel_MAT_3a. The visor material has VSR_CubeMap_Intensity 5
and VSR_Opacity 0.35. The static car has different values. Inspect the actual chase with the developer
glass-info command and material export numbers. Set the two scalars only on a new component instance.
The initial 65% experiment changed intensity alone. The 20% and 10% settings scale both values relative
to the source. Use `mevr skycarshell glass 100` for the original and `mevr skycarshell glass 10` for the
owner-selected setting. The preference is the default in the host-compatible mod, with no new asset download.

The shipped SKY1 v022 grip markers were 9.66 and 9.81 cm above the pivot. At pivot height the layer-zero
cross sections center near (0.627, -0.201) and (0.625, 0.232) metres forward and right of the eye.
Use these positions before wheel rotation for grip detection and hand targeting. The mesh and axis are unchanged.

Simulated driver captures (23:12:39.865 and 23:12:42.868) showed the lower hand placement. The engine reported reflection 0.5 and opacity 0.035, both 10% of stock. Replay did not confirm grip engagement. All 30 build-mono tests passed and the protected install restore reported zero differences.

### 15. Returning to the parking area after the Skycab crash, 2026-12-11

In the headset the movie ended and Shepard was standing at (-2024,34380,18841) in BioP_Exp1Lvl2.
ME2 still reported cinematic mode 6 and only Liara remained. Closing the VR menu or firing the
cinematic actions again did not restore control. The crash scene searches for the non-Liara
squadmate. Do not force the headset back to world mode while the game is waiting.

The map's built-in endcarchase event reproduces the transition without driving the course.
The bare map and the chase chapter both stalled with the old passenger code. The chapter
recorded Miranda as the prior squad member. Disabling the passenger copies let the scene finish
with both squad members. With the copies enabled again, retaining the rear mesh assets without
the source component material overrides also passed. This isolates the material copy, though
the exact object reference keeping the streamed level from reloading has not been traced.

The parking scene returned to the world at 23:48:44.266. Two consecutive on-foot samples
confirmed mode 0 by 23:48:52 with Liara and Miranda. The driver had the custom cockpit and
both seats in use beforehand. Rear mesh defaults can differ from the pawn's dynamic tints.
Liara still gets her own material overrides. Use skycar-chase.ps1 -CheckExit in a protected
test session and inspect the final squad list. Leave the switch off for an actual drive.

The player build also passed a bare map launch. The rear view at 23:56:26.583 showed Miranda
and the breather. The map reached TaxiCab_6 before the ending was triggered at 23:57:51.
At 23:58:58 Shepard was on foot in mode 0 with both squadmates. Both checks used the simulated
headset and the game's console event, leaving the full driven route for headset validation.
