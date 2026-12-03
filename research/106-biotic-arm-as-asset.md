<!-- SPDX-License-Identifier: MIT -->
# 106: The biotic arm as part of the character, not a floating overlay (2026-12-01, a plan)

The owner, 2026-12-01, after the first arm overlay (research/88 section 16) in the game: "this needs to actually like appear as if
it's on my arm. Right now it just looks like it's hovering above it as discrete menus. So the overall VFX looks pretty
unconvincing." Then a second concept (the left forearm and hand in dark armour, violet energy running in channels inlaid in the
plates, emblem panels with power icons on the forearm, a glowing band at the wrist, icons on the back of the hand and a finger, a
little light spilling off the fingers) and: "do some deep planning into how you could actually make this look like an in-game
asset ... we have multiple pieces of armor, so if we can't actually cut into the armor, that makes a lot of sense. I just want to
have a better integration with the biotics, just so it doesn't feel like it's a floating video game asset, but it's actually a
part of the character."

Status: **the new design (v2, round 5, the Tech tile's) is the player's arm by default since 2026-12-02** ("The new design by
default" at the end); the first overlay stays behind `armEmblems = old` / `armEnergy = old|both` and stands in where no shell fits.
The engine route's spike (section 8)
found nothing of the game's to reuse: its biotics on a body are a whole-body sheen, so the device is ours (section 3). Section 9:
each armour's forearm surface is cut from the game files and posed on the live skeleton; it sits on the drawn armour on ME1 and
ME2 (checked by snapshots and numbers). The biotic look on it is next.

## 1. Why the first one floated (measured, 2026-12-01, ME2 fake headset)

1. **The badges were an OpenXR quad layer** (`plugin/PowerWheel` `ArmLayer`, canvas `powerarm`). The runtime composites a quad over
   the finished eye image: nothing occludes it (not the arm, not the right hand, not the world), it has no depth, and however close
   it is placed it reads as a panel in front of the arm. No placement fixes that.
2. **The energy was shaped round a guessed tube** (`vfx::EvaluateHand`'s `arm`: a taper of 6.2 to 4.7 cm, then a flat hand), not
   the armour: points floated off the plates in some places and sank into them in others.
3. **Everything near the arm was faded by the renderer's own rules**: the ribbons' `StreamNearFade` (0 at 0.4 m, full only at 1.6 m:
   the veins were invisible at 0.45 m; fixed with the `nearOk` bit), the sprites' `NearEyeFade` (40% at 0.45 m; fixed the same way),
   and the sprites' soft-particle `DepthFade` with a 6 cm soft edge (`params.w`), which dims anything within a few centimetres of
   the arm's own surface: the very place it should be brightest. Still to fix: a surface effect needs a decal-style test
   (`DepthTest`, 1-2 cm tolerance), not a soft fade.
4. **Discrete, uniform particles** (408 points, 14 veins, arcs, wisps) read as a cloud round the arm, not as energy in it.

What makes something read as part of the character, in order of weight: it is occluded by and occludes the right things (depth);
it moves rigidly with the bones that carry it (no lag, no swim); its light lies on the arm's real surface (not near it); the arm is
lit by it (the plates catch the glow); and it is restrained (structure, not confetti).

## 2. What each route can do (the two surveys of 2026-12-01)

### The game's renderer (an engine asset)

- **Possible.** A device made of static meshes (plates, band, emblems) attached to Shepard's body mesh at `LeftElbowTwist1`,
  `LeftElbowTwist2` or `LeftWrist` (`SkeletalMeshComponent.AttachComponent`, the pattern of `game/CollarCap.cpp:309-397`: a
  `KActorSpawnable`'s component, collision off, Shepard's light environment set on it). It twists with the forearm (arm IK turns the
  twist bones by 0.45 and 0.9 of the hand's roll). The game draws it: real depth, both eyes, the game's own bloom.
- **Materials are the wall** (research/86 sections 7.3-7.4, research/48 lines 892-923, research/47 lines 186-191): LE can't compile
  a material; every look comes from an existing parent compiled for that vertex factory (static-mesh parents for static meshes;
  skinned-only armour materials draw nothing on a static mesh, research/29 lines 822-825). Per instance we can set scalars, colours
  and textures at run time (`CreateAndSetMaterialInstanceConstant`, then `SetScalar/Vector/TextureParameterValue`: proven on LE1's
  cockpit and on every game's hair, `game/HairLook.cpp`).
- **A live texture is possible**: the cockpit put a live picture on a mesh through an instance of `EngineMaterials.EmissiveTexturedMaterial`
  with a render target as its texture (research/47 line 359). So the device's surface (channels flowing, icons, cooldown fills) could
  be painted by us every frame into that render target, with any shader, while the engine draws the geometry.
- **Costs.** A package per game (`tools/cockpit/package` is LE1 only; the sequels need the packager ported and a survey of their
  static-mesh parents), a TOC entry and a game restart to install (MEVR Setup already writes TOC entries), and a fit over every
  armour (ME1's three weights, ME2's run-time composite armour and its separate pieces, ME3's, the DLC armours): a solid device that
  fits the bulkiest forearm floats off the slimmest. Unlit parents look flat on metal; lit ones (`TexturePaint_2Tex_Color`) are LE1's.

### Our renderer (`plugin/VfxDraw`, drawn into each eye)

- **Possible.** Any shader: flowing noise, fresnel, refraction of the scene colour, emissive panels, text; HDR emission with bloom; the
  composite already lights the room (and the arm) from the scene's depth (`RoomLight`).
- **Depth.** ME2 and ME3 give the effect pass the eye's scene depth by default (research/86 sections 9.8, 10.8: 586 of 588 and 424 of
  426 eye draws). **ME1 doesn't**: `DepthCaptureLe1::OffersPeek()` is false (`plugin/DepthCaptureLe1.cpp:489-495`); the per-pass
  world copies (`gWorld[2]`) exist but only run with `[Stereo] submitDepth = 1`. Whether the drawn arm is in the sequels' captured
  depth is [verify] (research/80 lines 115-119; ME1's is, research/78 lines 406-409).
- **Pose.** Today the host gets two points and two directions once a tick (`HandEvent`: wrist, elbow, palm, fingers). The mod can read
  every bone's full transform (`engine/Skeleton` `SpaceBases`: quaternion, translation, scale), the left chain's 20-odd bones
  included (shoulder, elbow, the two twists, wrist, five fingers by three joints, `Prop02`).
- **Costs.** A skinned or posed mesh pass in `VfxDraw` (new `ArmVS`/`ArmPS`, a bone palette, textures at t8 and up, a decal-style test),
  no mesh loader yet (a generated mesh like `ShellMesh`, or a small reader), ME1's depth to add, and the depth is at the engine's
  render resolution, point-sampled (edges can step on an upscaled eye).

## 3. The recommendation: one device and one skin, both in our renderer, on the real arm

Two pieces, designed together, so neither depends on the armour's own textures or mesh:

1. **The skin of energy, on the armour itself** (a deferred surface pass). For every pixel near the arm (a screen box round the
   left chain), the pass reconstructs the scene's surface point from the eye's depth (`SceneDepthAt`, the view's tangents `tanFov`),
   expresses it in the arm's frame (how far along the forearm or hand, the angle round it, how far from the axis), and, where that
   point belongs to the arm (within its envelope, which the full bones give exactly), shades it: veins that run along the arm
   toward the hand and pool in the armour's creases and seams (the depth's curvature finds them: a crease is where the surface
   bends inward), a slow pulse flowing to the fingers, the plates' edges catching a rim of light (the depth's normals). Because it
   is the real surface, it wraps every armour, every piece, every DLC, and the right hand or the world in front hides it exactly.
   This is the concept's "channels in the plates" without cutting the plates: the light follows the seams the armour already has.
2. **A worn device for the readout: a biotic amp bracer** (a mesh drawn by us, posed from the bones). A band at the wrist (the
   concept's glowing ring) and a slim spine of segments along the top of the forearm to the back of the hand, each segment an
   emblem panel with a power's icon; its cooldown is the panel's own light filling it (the energy in that channel rising), the
   seconds small beside it while you look. Hardlight, like the omni-tool's projection: translucent plates with bright edges
   projected a few millimetres off the armour from an emitter at the wrist, so it reads as Mass Effect technology on any armour (a
   hologram may sit over a pauldron or a seam; a solid part would clip). It rides on `LeftElbowTwist2` and `LeftWrist` exactly
   (rigid per segment, so it never swims), and the arm's depth occludes its far side.
3. **Restraint.** The cloud (points, arcs, wisps round the tube) goes; a few motes spill off the fingertips and the edges, as in the
   concept, only while the focus is held.

Why not the engine asset first: the look we need (light flowing in creases, panels filling, a hardlight surface) is shader work the
engine can't take without new materials; per-game packaging, installs and restarts slow every iteration; and a solid device over
many armours clips. Its strengths (native depth and bloom) we get from the sequels' depth today and ME1's once added. Kept as a
fallback: if the in-eye pass can't be made to sit on the arm convincingly, a static-mesh device with an `EmissiveTexturedMaterial`
instance whose texture is our render target (the cockpit's live picture) is the engine route with the same painted surface.

## 4. The phases (each ends with a check that needs no headset)

0. **Groundwork.**
   - a. The left chain's full pose to the host: a new event (or `HandEvent` grown; size-checked, host and mod deploy together)
     carrying the transforms of LeftShoulder, LeftElbow, LeftElbowTwist1/2, LeftWrist, the 15 finger joints, from `SpaceBases`
     through `engine::ToTracking` (`game/PowerVfx.cpp` `FillBody`, `DrawnLeftHand`). Check: unit test of the packing; the bones
     drawn as lines in a snapshot over the drawn arm on ME2.
   - b. ME1's eye depth for the effects: `DepthCaptureLe1::OffersPeek()`/`PeekWorld` from its `gWorld[]` copies, and a capture-only
     mode while `vfx::WantsDepth()` (the sequels' `DepthLayer.cpp:1382-1438` pattern). Check: ME1's `copied-left` snapshot with a
     dash or bolt hidden behind a wall.
   - c. An offline bench: `tools/vfx-preview` with an arm in its room (colour and linear depth): first capsules from the bones, then the
      player's own forearm mesh dumped locally (`tools/rig` `mevr-rig inspect ... --dump`, never committed) so the skin pass is judged
      on real armour plates offline. Check: preview PNGs of the skin and the bracer on ME1's, ME2's and ME3's forearm meshes.
   - d. The surface test: a decal-style `DepthTest` (1-2 cm) and the close fade for everything on the arm; the soft-particle fade only
     for what flies.
1. **The skin.** `ArmSkinPS` in `VfxDraw` (a screen box round the chain, the deferred reconstruction, the arm frame from the bones,
   creases from the depth's curvature, flow toward the hand, the discipline's palette: violet, the omni-tool's orange for Tech),
   driven by the gestures' focus and the look at the arm (`core/vr/ArmOverlay` `StepLook` stays). Check: the bench's images; ME2's
   `copied-left` against `source-left` at the watch-check pose (`tools/le2-halcyon-run` with `make-walk-recording.py --hands-at
   0.12,0.30,0.30 --pitch -45`), the right hand passed in front of the arm hiding it.
2. **The bracer.** Its mesh generated in code (a band and four to six segments, their size from the forearm's measured envelope per
   game: the bench's dumps give each armour's radius at the wrist and mid-forearm), posed rigidly per segment from the bones; its
   shader: hardlight (fresnel edges, a faint scan, the scene colour slightly refracted through it), the icon panels from
   `plugin/PowerIcons`' pictures in one atlas texture, each panel's fill from its power's cooldown (`arm_overlay::Badge`), the seconds
   only while looked at. The OpenXR quad (`ArmLayer`) is removed. Check: the bench on the three games' forearms; ME2 and ME3 in the
   game; the arm turned palm up and palm down (the segments ride the twist bones).
3. **Integration pass.** The arm lit by its own energy (the composite's room light from a light on the forearm), the motes off the
   fingertips with the focus, the hand's existing glow and wrist ring folded into the band, tech in orange. Check: the bench, then
   one sampled game run per game (`fake-headset-run`, `sequel-run`), frame cost measured (`perf-measurement`: the skin pass covers
   only the arm's screen box).
4. **The headset.** The owner's look and feel (a line in `notes/headset-checklist.md`).

## 5. Risks

- **The arm in the sequels' depth is unproven.** If the captured depth is taken before the body draws, the skin has no surface; then
  the bones' envelope stands in (the bench shows how good that is) until the capture moves.
- **Depth resolution.** The engine's depth is at render scale, point-sampled; the skin's edges may step on an upscaled eye. A
  bilateral upsample against the eye's colour is the known fix.
- **A tick behind.** The pose comes once a game tick; the drawn arm is that tick's too, so they agree; the head is per eye. Fine
  unless the host ever extrapolates the arm.
- **Cost.** A deferred pass over the arm's box at 4352 x 2448 per eye; bounded by the box (a fifth of the eye at most when looked at),
  measured in phase 3.

## 6. Decisions for the owner

1. The route: our renderer (the skin and the bracer, recommended) / the engine asset (a packaged device, per game) / a spike of each.
2. The readout's carrier: the bracer's panels (recommended) / icons as decals straight on the armour / both.
3. When it shows: the bracer always worn and dim, brightening when looked at or with the focus (recommended) / only when looked at.
4. The bracer's material: hardlight like the omni-tool (recommended: it survives every armour) / solid plates.

## 7. The owner's lean to the engine route, and the game's own effects it can reuse (2026-12-01)

The owner: "I think the engine asset is likely a better bet, what do you think? Is there existing game vfx we would leverage?" Agreed,
on one condition: not a new asset modelled from nothing (that is the route with the material wall and the fit over every armour), but
the game's own effects, which BioWare already made to work on every armour, reused:

| Piece of the concept | The game's own effect | What it gives | What is unknown |
| --- | --- | --- | --- |
| Energy in the armour | The pawn effects materials: every character material ships `CombinedEffect_EMT_*` variants (ME1: `EMT_B_BioticMode` 9, Lift 10, Throw 11, Warp 12, Stasis 15, `EMT_HoloWipe` 30; research/57 lines 128-131), switched by `BioPawn.SetEffectsMaterialType` and dimmed by `SetFractionOfEffectsMaterialEnabled`; the sequels' `RvrEffectsMaterialUser` (research/trilogy-hair lines 255-259). Barrier already shows as "a sheen on the arms and the gun" in all three games (research/86 section 10.2) | The armour's own material lit with biotics: on every armour piece and DLC by construction, the engine's depth, stereo and bloom | It covers the whole pawn (the legs seen looking down too); whether the sequels' separate armour pieces let it stay on the arms; never tried on Shepard in first person |
| Light spilling off the hand | The caster crusts: ME1's purple crackle on the tracked left hand (0.3-0.9 s), ME2's charge burning on the left arm (0.05-0.35 s), ME3's orb at the fingertips (research/86 section 10.2) | Native particles on the hand's bones | Which templates stay on the hand alone (the Charge's covers the pawn: research/88 lines 185-190); held for the focus's length rather than a cast's |
| The readout (icons, cooldown) | The omni-tool's hologram gauntlet: ME1/ME2 `Mesh.OmniArm` as mesh particles at `LeftElbowTwist2` with `HologramType1/2` (`TTMain`, `TTRing02`), ME3's `OmniTool_LeftFull_VCFX_M` (game/OmniTool) | BioWare's own gauntlet, fitted to every armour, in the game's hologram look | A biotic version needs its own material on the emitter: a copy of the template with our instance of the hologram parent (violet, our icon texture or a render target we paint, research/47 line 359); LE1's `ParticleSystemComponent` has `InstanceParameters`/`SetMaterialParameter` but no per-emitter override list, so the copy is the likelier way; ME3's effect is another system |

A spike before any art, each step a console probe and a snapshot on the fake headset (`mevr omnitool params` already lists the
gauntlet's emitters, modules and material parameters): (1) the biotic effects material on Shepard in first person (ME1
`SetEffectsMaterialType(EMT_B_BioticMode)` with a fraction; on the sequels the call Barrier makes, found with `mevr calltrace`), how it
looks on the arms and whether it can be kept off the legs; (2) a caster crust held on the left hand; (3) the omni-tool gauntlet
spawned with our own instance of its hologram material in violet. Our renderer stays only for what the game can't draw (the seconds
as text, if wanted).

## 8. The spike's result: the game has no biotic arm to reuse (2026-12-01, fake headset, ME1 and ME2)

The owner, on the sheets: "it just looks like that the in-game effects already are just almost applying an overlay instead of any
sort of distinct type of feature." The measurements agree. Each effect was judged in three poses with the left hand placed so it
could not be missed (`make-walk-recording.py`: the back of the arm `--hands-at 0.06,0.30,0.30 --hand-pitch 30 --pitch -45 --plan
roll@-90:900`; reaching `0.14,0.22,0.48`, pitch 40, view -25, roll -60; palm up `0.08,0.30,0.30`, pitch 20, view -45, roll 90).
ME1 at UNC20 (a Soldier, `mako-start.ps1` then `power-arena.ps1 -Here`), ME2 on Save 4 with `qa-combos` `le2-adept-biotics.json`.

| Effect | ME1 | ME2 | Verdict |
| --- | --- | --- | --- |
| The pawn's effects material (`mevr armfx emt`) | BioticMode (9): a violet rim on every plate; Lift (10) a fainter blue rim; Stasis (15) solid blue | `Biotics`: a violet crackle texture over every plate; `Tech`: the same in orange (the group's names: Biotics, Cryo, Fissure, Tech, electric) | A sheen over the whole body, both arms, the gun and the legs seen looking down: no shape of its own |
| Kept to the left arm (`armfx parts`, `part <i>`) | not run (dropped after the owner's verdict) | Shepard's armour is one `SFXCompositeSkeletalMesh` (pieces: it, the head, three weapons): no arm piece. `MeshComponent.SetEffectsMaterial` / `ClearEffectsMaterial` per piece did not take the glow off the body once set | It can't be held to the arm on ME2; ME1's armour is one mesh too |
| Dimmed for a cooldown | `SetFractionOfEffectsMaterialEnabled` 0.4 looked as 1.0 | the piece's fraction 0.25 and 0.6 looked as 1.0; its effect MIC's only scalar is `FractionOfEffectEnabled` (= 1), and 0.2 there looked the same | No intensity to drive |
| Caster crusts (`armfx crust`, `BioVisualEffect.CreateCrustEffect` on the default object, 15 s) | `Biotics_Charge_001`, `Biotics_HandFlash`, `Biotic_HalfCharge`: made, nothing visible in any pose | `Throw_Charge_VFX`, `Warp_Charge_VFX`, `Pull_Charge_VFX`: made, nothing visible | Not seen in first person (short emitters or owner-hidden: not chased). A `ParticleSystem` given as the template faults ME2 at `MassEffect2.exe+0xD8D9D`: the probe passes `BioVFXTemplate` only |
| The omni-tool gauntlet (`mevr omnitool on`) | The orange hardlight sleeve, rings and panels, fitted to the forearm in every pose: the one shaped thing | made (`BioVisualEffect`), nothing visible in any pose | ME1's has the shape; neither has colour parameters to tint (`armfx tint`: 0 bindings on both) |

So the game draws biotics on a body only as a material over all of it. The concept's arm needs a feature with a shape: a device on
the forearm, with regions per power and a fill. Nothing BioWare made gives that; the gauntlet comes closest in form and can't be
recoloured without its own material (a copy of the template with an instance of the hologram parent, section 7), on ME1 only. That
puts the work back on section 3's route: our own device, drawn on the tracked arm in our renderer with the eye's depth, in the
gauntlet's design language (hardlight rings and panels) and violet. The body material is left out (or kept only as the cast's flash,
where a whole-body sheen is right).

The probe stays for later spikes (test only, `game/ArmFxProbe`, ME1 and ME2's consoles): `mevr armfx emt list | emt <type|name>
<fraction> | emt off | find <text> | crust <text> [s] | tint <r> <g> <b> | parts | part <i|all> <name|off> [fraction] | mic <i>
<scalar> <value>`; ME2's console now also takes `mevr omnitool on|off|params` as ME1's does.

## 9. Fitting any armour: the shell from the game files (built and checked 2026-12-01, ME1 and ME2)

The owner: "How do you think you could build the biotic look? Especially since it needs to adapt to any armor set", then "Yes
please" to the plan: take each armour's real forearm surface from the player's own game files, pose it with the game's bones each
frame, and draw the biotics on it rather than around a guessed arm (why the first overlay floated, section 1). Step one, the surface
and a check that it sits on the drawn armour, is done.

**The pieces (all landed):**

1. **The cut, offline** (`tools/rig/Shell.cs`, `mevr-rig shell <package> <mesh>` and `shell-all <CookedPCConsole> [--packages
   regex]`; tools/rig/README.md "Arm shells"): from LOD 0, every vertex with at least half its weight on `LeftElbow`,
   `LeftElbowTwist1/2`, `LeftWrist` or a left finger, the triangles among them, each vertex and its authored normal (TangentZ;
   83-98% of them point away from their bone's axis, so the sign is taken from the majority) stored in each of its bones' bind
   frames (Skeleton.Rest, as the contact shapes'). One file per mesh, `%LOCALAPPDATA%\MEVR\rig\<GAME>\shells\<mesh>.shell.bin`
   (`MEVRSH01`). ME1: 73 shells from Shepard's armour packages (660-1,400 points, 1,100-2,400 triangles); ME2: 81, where Shepard's
   N7 armour is a runtime composite (`SFXCompositeSkeletalMesh`, its `SourceMeshNames` the pieces) and its sleeves piece
   (`HMM_ARM_SHP?_Slv_MDL`) carries the whole forearm and hand. A few seconds a game. Game data: local, never committed.
2. **The reader and the pose** (`core/vr/ArmShell`, tests/ArmShellTests.cpp): the file read with every count and index checked;
   carriers bound to the live skeleton by name; each point and normal posed linearly by its bones' SpaceBases (the GPU's own
   skinning rule), then by the component's LocalToWorld. 800-1,400 points cost 0.07-0.14 ms of the game thread a tick.
3. **The probe** (`game/ArmFxProbe`, test only): `mevr armfx shell on [stride] [offset cm] [frame|persistent|vfx]` loads the
   shells of what Shepard wears (ME2's composite through its pieces) and draws them each tick; `mevr armfx wear auto` puts another
   armour loaded in the level on Shepard (his own body type: ME1's female medium armour on male Shepard's skeleton was pulled out
   of shape), `wear off` puts his back.
4. **Our renderer draws it** (HostServices v52 `setArmShell`; `core/vr/VfxDash` `AppendShell`): the probe's `vfx` mode sends the
   posed points, normals and parts in tracking space each tick; the host draws a 2.5 mm dot per point facing the eye with the power
   VFX's renderer, 0.16-0.26 ms an eye. ME1 shows none of the game's own debug lines in the eyes (`Actor.DrawDebugLine`, neither the
   frame's nor the persistent ones, though every call succeeds), so this is the path on ME1, and the path the finished effect uses.

**The check:** each armour in the three poses of section 8, a snapshot with the shell and one without, and per line or dot pixel its
distance from the drawn arm in the bare snapshot (the dark armour), with the shell 3 mm out along its normals and on the surface:

| Game, armour, how drawn | On the arm | Within 8 px | p95 | Image |
| --- | --- | --- | --- | --- |
| ME2, N7 sleeves (composite), the game's lines, 3 mm out | 70-77% | 83-91% | 14-31 px | 4352 wide |
| ME1, medium `HMM_ARM_MEDb_MDL`, our dots, 3 mm out | 89-93% | 97-100% | 1-6 px | 1912 wide |
| ME1, the same, on the surface | 94-99% | 100% | 0-1 px | 1912 |
| ME1, heavy `HMM_ARM_HVYa_MDL` put on him, our dots, 3 mm out | 61-90% | 88-100% | 2-13 px | 1912 |
| ME2, N7 sleeves, our dots, 3 mm out | 79-94% | 89-100% | 1-23 px | 4352 |
| ME2, the same, on the surface | 75-89% | 97-99% | 2-5 px | 4352 |
| ME2, medium `HMM_ARM_MEDe_MDL` put on him, our dots, 3 mm out | 88-91% | 95-100% | 1-7 px | 4352 |

What lies off the arm is a band at the silhouette's edge: points on the side of the arm pushed 3 mm out (30-50 px at the forearm's
width of about 950 px in ME2's reach pose), and the armour's lighter plates the dark-pixel mask doesn't count as arm (the heavy
armour's palm-up pose, 61%). The pictures agree: on every armour and pose the points sit on the plates, the fingers follow the fist.
ME2's dots are hidden behind the armour by the eye's depth; ME1's are drawn over everything (no depth there), the far side left out
by the normals.

**Found on the way:** b8014700's `bool const` in the sprite shader had failed every power VFX shader on every game (no biotic hand,
bolt or dash drew); fixed in 30e8a7c9, and ctest `mevr-vfx-shader` now compiles them offline.

**Not checked yet:** motion (the poses were held still: a shell posed from one tick's bones against a body drawn from another would
swim; the next step's moving replay will show it); female Shepard (`HMF_` shells were built, not run); ME3 (`shell-all --game LE3`
not run, its renderer has the same VFX path); armour outside Shepard's packages (a mod's or DLC's: `shell-all` without
`--packages`, or `mevr-rig shell` on the one).

**Next:** the biotic look drawn on the shell (section 3's skin, now on the real surface): the plates' seams found from the shell's
curvature with energy run along them, a sheen at grazing angles, light spilled onto the plates around them, the cooldown as bands
from wrist to elbow; MEVR Setup building the shells as it builds the body spheres (`src/install/Bodies`).

## 10. Building the look: intention, a judge at every stage (the owner's rule, 2026-12-01)

The owner, on starting the look: "be sure that you have a judge at each stage of development against the concept art along with
intention for your development process". So every stage below states its intention first (what it is for in the concept, how it
will be built, what passing looks like), and ends with a judge's verdict on in-game snapshots, recorded here before the next stage
starts.

**The concept art** (the owner's, 2026-12-01; local only, `concept/` is gitignored): `concept/biotic-arm-channels.png` (the one to
build: dark plated armour with violet-blue energy inlaid in channels between the plates along the forearm, a glowing band at the
wrist, emblem panels with power icons set into the forearm's plates, icons on the back of the hand and a finger, energy continuing
onto the hand in finer veins, light spilling off the fingers in arcs and wisps) and `concept/biotic-arm-badges.png` (the first:
energy wrapped round the whole arm, badges with a power icon, a countdown and a fill arc per power). The owner judged the first
overlay against them as floating discrete menus (section 1); the channels concept is the target, the badges' per-power countdown is
the readout's job.

**The rubric** (scores 0-5 each; a stage is judged on its own lines and on R1, which no stage may lower):

| | Line | What the concept shows |
| --- | --- | --- |
| R1 | Seated | The energy belongs to the armour: it follows the plates' own forms, in front of or between them, never hovering beside the arm, in every pose |
| R2 | Channels | Bright channels run along the forearm between the plates and branch toward the wrist: a white-blue core inside a violet halo, fine electric filaments in them |
| R3 | Plates stay plates | The armour stays dark metal between the channels: energy in its seams, not a sheen over everything |
| R4 | Light | The plates beside a channel catch its light on their edges; the energy lights what is round it |
| R5 | Wrist and hand | A bright band round the wrist; the energy continues onto the back of the hand and the fingers in finer veins, light spilling off the fingertips |
| R6 | Readout | Each power has a place on the arm (an emblem panel set into a plate) whose readiness can be read |
| R7 | Fidelity | Layered, animated (energy flows along the channels), bloomed; no flat dots, jaggies or flicker |
| R8 | Comfort | Readable at arm's length in the headset, not glaring, steady in stereo |

**The judge:** an agent of its own for each stage, given the two concept images, this rubric, the stage's intention and the stage's
sheets, and not my reading of them (so its verdict isn't anchored on mine): it scores the stage's lines and R1, says what most
separates the result from the concept and the three changes that would close the gap most, and passes or fails the stage's
intention. A failed stage gets up to two rounds of its fixes before it goes to the owner as it is, with the verdicts.

**The sheets:** ME1 at UNC20 (`fake-headset-session.ps1`), the three poses of section 8, Shepard's medium armour and the heavy armour
put on him (`mevr armfx wear auto`); ME2 at the stages that change what the host draws (1 and 4), its N7 armour and a medium one.
Between game runs, the stage is worked on frozen frames: the probe writes the posed shell beside a bare snapshot of the same held
pose, and `mevr-vfx-preview` draws the stage's effect over that snapshot with the snapshot's own eye pose and field of view, the
host's own renderer, in seconds.

**The stages and their intentions:**

1. **Energy in the seams** (R1, R2, R3, R4, R7). For the concept's channels. Each armour's plate lines found from its own mesh in the cut
   (hard edges between faces, the open borders of separately modelled plates, creases), chained into lines along the forearm and the
   back of the hand, sent with the posed shell; the host draws a hot core in a violet halo along each line with pulses flowing toward
   the hand. Passes if on both armours the energy follows that armour's own lines (two different patterns), reads as inlaid, and the
   plates between stay dark. Risk: a low-poly armour whose plates are only in its textures has few hard edges; then its lines come
   from its textures' plate gaps (a stage 1b).
   - **Round 1, the mesh's lines:** too few (ME1 medium 4 chains, heavy 1, ME2's N7 sleeves and medium armour none): the plates are in
     the textures. **Stage 1b:** the lines traced in each armour's normal map (`TextureLines.cs`: the steep texels inside the arm's own
     texture area, closed, thinned, traced, each point tied to its face; ME1 medium 42 lines of 104 cm, heavy 53 of 138 cm, ME2 N7 179
     of 272 cm, medium 66 of 209 cm; they lie on the plates' edges and grooves, the forearm's long groove among them).
   - **Round 2, lines as ribbons:** thin dashed white lines, then continuous violet-blue channels with crackling filaments. The owner:
     "Right now they just look like lines, they don't have the ethereal nature of biotics. It looks very flat." Flat strips can't be
     ethereal: the lines became the **source**, the stage's intention changed to **a field of biotic energy on the arm whose veins are
     the armour's own lines**: soft violet light on the plates round each vein (fading over 3 cm: the stage 3 light brought forward),
     the veins (a violet body, a blue-white core, filaments), the Charge's noise wisps born on the veins, lifting off and flowing toward
     the hand as they burn out, a faint violet mist floating a centimetre or two off them, and a slow shimmer warping what is behind.
     Passes if it reads as biotic energy belonging to that armour (following its lines, not a generic glow), alive (judged on animated
     strips, not one still), with the armour still readable under it.
   - **Round 4, judged** (ME1 medium and heavy, ME2 N7 and medium, three poses each, two animated strips): **FAIL**. R1 3, R2 2, R3 2,
     R4 1, R7 2, R8 3. Its read: only ME1's medium armour partly reads as energy following its own armour; the lines are hairline
     dashes, not channels; ME2's dense traces (179 lines on the N7) and the plate light within 3 cm of any of them make a violet coat
     over the whole sleeve that ends in a hard edge at the shell's elbow end; short traces (a ladder of dashes, a ticked ring on the
     heavy armour) match no visible plate; the crackle re-rolls every frame (a stereo shimmer risk) and no energy visibly flows along
     the lines. Its three changes: a few continuous bands along each armour's major seams, branching toward the wrist, the short traces
     dropped; no coat (light only near a channel, the effect fading toward the elbow); flow and breathing instead of flicker, the wisps
     shorter and hugging the surface. The owner, the same hour: "for the different regions on the arm, the veins and the kind of lit
     areas were slightly different colors to demonstrate the different zones for the biotic abilities. Ideally, the veins would look a
     little bit more wispy, less definite, and it would loosely follow the armor, not be so rigid."
   - **Rounds 5-9, channels and zones:** the shell (version 4) carries five **streams** per armour (`tools/rig/Streams.cs`: from the
     elbow end to the wrist, one branching at 60% of the way, each 6 mm step steered along a plate line where that line runs along the
     arm and away from the other streams); the host draws them in the arm's four zone colours (`ArmZone`: cobalt by the elbow, the
     palette's violet, magenta by the wrist, indigo on the hand), wandering a few millimetres off their line, fading toward the
     elbow, with the plate light only within 2 cm of a stream.
   - **Round 9, judged** (the same four armours and poses, in the game; the judge's second round): **FAIL**. R1 2, R2 2, R3 3, R4 1, R6 3,
     R7 3, R8 3. Its read: crisp, jagged electric lightning (hairline filaments with sharp kinks, a tangle at the wrist), not wispy
     biotic energy; in the reach pose two rails trace the forearm's outline on all four armours; ME2's medium armour gets the N7's layout;
     nothing on the plates catches a stream's light, only a flat indigo wash; on ME2 the snow just past the arm's edge goes darker (light
     should never darken); grainy speckle in the halo and wrist branches that change every 0.1 s. Its three changes: soft wide bands in
     place of filaments, frayed into smoke, any crackle a faint accent; the streams off the silhouette onto the arm's face and along the
     visible seams, so each armour gets its own layout; local light on the plate edges beside a stream in place of the wash. The owner,
     the same hour: "Something about the veins, light needs to radiate from them. So we would almost need a subtle cloud".
   - **Round 10, light radiating from the veins** (frozen frames of round 9's poses on ME1 and ME2): what made the lightning, found by
     taking layers away one at a time: the vein-side wisps (noise flames drawn out 4.5 times, hot), the 0.6 mm filament and the stream's
     own 6 mm wobble with the faces' normals jumping at every plate edge. Now each vein is three soft ribbons: a broad glow about 3 cm
     across (the light it gives off: the trail shader's `soft` flag, a Gaussian across with no line in it), a soft body and a soft-edged
     core that swells as a pulse passes; the run smoothed over a centimetre (places) and 1.2 cm (normals) before the wander; each ribbon
     point its own brightness (`Trail::shade`, the trail's `pts[k].w`; one opacity per 4 cm piece banded the arm); the filament and the
     sparks gone; the wisps short violet smoke with soft edges and light only (`Sprite::glowOnly`: no dark cover), and their and the
     shimmer's warp cut to a third (it pulled the arm's dark onto the snow past its edge); the plate light a rim within 1.6 cm, falling
     off with the cube, breathing along the arm with no grain; the mist halved; veins seen edge-on fade. Still open for round 11: the
     streams' layout (the rails on the outline in the reach pose, the branches' tangle at the wrist in the palm pose, one layout for ME2's
     two armours), which is the shell builder's (`Streams.cs`).
   - **Round 11, uneven light with depth.** The owner, on round 10's frames: "The radiation is far too uniform and makes it look very
     flat". A smooth Gaussian of one width along every vein is a neon tube, and five of them a coat. Now: the glow and the body
     **billow** (the trail shader's `billow` bit: two layers of the noise texture fixed to the line by `Trail::along`, millimetres along
     the vein packed with the shade into `pts[k].w`, drifting toward the hand at two speeds so the cloud changes shape; its edge wider
     where dense, thin where not; `seed` per vein); the light gathers in **pools** a hand's width apart that drift toward the hand with
     little between; each vein **surges** and ebbs on its own over seconds; and bright **knots** drift along each vein (one per 11 cm,
     born at its elbow end and gone at its hand end, flaring now and then), each a soft cloud round a hot heart that lights the shell's
     points within 4.5 cm by how much each faces it (`AppendLightKnots`), so plates and edges turned to a knot (the heavy armour's
     disc) catch its light and the armour takes form from it. Judged on frozen frames and two animated strips (2 s).
   - **Round 11, judged** (frozen frames and strips, both games): **FAIL**. R1 3, R2 2, R3 2, R4 2, R7 2, R8 3. The elbow half has the
     uneven, knotted light the owner asked for; the wrist half is an even magenta flood over whole plates; the zones meet on straight
     lines (slabs, a box at the elbow end); a grainy fringe round the outline; no wrist band, the hand dark. Its changes: light only
     near the veins and knots with dark plate between, magenta down to cobalt's level; the zones blended over a long wobbled gradient
     and the ends faded softly; the plates' edges lit beside the veins, a wrist band and veins on the hand.
   - **Round 12, to the shoulder** (the owner, the same hour: "this needs to go up the arm to the shoulder. The problem right now is
     the end at the elbow it's too stark"). The shell takes the upper arm (`LeftShoulder`, `LeftShoulderTwist*`; not `LeftCollar`),
     `along` runs -1 at the shoulder, 0 at the elbow, 1 at the wrist, each part on its own bone's line (`ArmAxes` in `Shell.cs`), the
     streams start at -0.85 (or 0.10 inside a shell's cut end, if that is nearer the hand) and march along each part's own line; a piece with no forearm is not the arm (ME2's
     shoulder pads and torso slivers carry the upper arm's bones too: the sleeve that runs on to the wrist is). ME1 medium 1,745
     points and 7 streams (2 branches) of 183 cm, heavy 2,098 and 8 of 295 cm; ME2 N7 sleeve 846 and 9 of 286 cm, medium 779 and 10 of
     323 cm. The host fades the energy out over the third of the bone nearest the shell's cut end (`EndFade`, from the shell's least
     `along`: the shoulder now, the elbow on an old shell). The zones are one coordinate along the arm (`ZoneAt`: cobalt the upper arm,
     violet the forearm's elbow half, magenta its wrist half, indigo the hand), each boundary blended over a sixth of the forearm and
     more and moved per vein; the ribbons carry it per point (`Trail::zone`, `zoned`) and the shader blends the zones' palettes
     (`HeatZone`); the dots blend their colours (`ZoneColourAt`). Magenta is bluer and 0.72 as bright; the billow's noise is coarser
     (the grain was the texture's finest octave).
   - **The bent wrist in the gate's frames** (the owner, 2026-12-02: "please fix the wrist, it still looks like it's bent and not a
     natural pose at all"): the test poses', not the arm IK's. Their controllers (`make-walk-recording.py --hand-pitch`) were tilted
     20-40 degrees for the hands at the chest, where the forearm rises steeply from the elbow, so the hand bent up off it (worst palm
     up); a real hand holds the controller at about 45 (the owner's recordings). A sweep in the game (-30 to 75) showed the hand
     running on from the forearm at 60 for the back and palm-up poses and 45 reaching (roll -20 instead of -60); the gate's poses use
     those now. In the game the badges burned into white blobs (the HDR picture and the bloom): their light cut to a third.
   - **ME2's run of round 9 ended in a crash** at its last step: the probe's `wear off` put Shepard's original armour back through a
     raw pointer, and ME2's composite mesh (built at runtime) had been collected (SetSkeletalMesh reading `0xFFFFFFFFFFFFFFF8`;
     gotchas/kept-pointer-another-object). The probe keeps it as a `ue3::Kept` now and refuses a gone original; the gate script doesn't
     put ME2's back (the run's restore does).
2. **The edge glow** (R1, R4, R7). For the concept's charged silhouette: a soft violet rim where the forearm turns away from the eye,
   strongest at the wrist, gone by the elbow. Passes if it follows the silhouette in every pose and adds depth without washing the
   plates.
3. **Light on the plates and the wrist band** (R4, R5). The plates beside a channel lit by it (light painted on the shell, falling off
   with distance from the channel and turned with the surface); the band of light round the wrist; finer veins on the hand. Passes if
   the channels look like they light the armour and the wrist reads as the concept's band.
4. **The cooldown** (R6, R1). For the emblem panels and the badges' countdown: one band of the forearm per equipped power, wrist to
   elbow, its channels filling like the game's water as the power recharges, its emblem pressed onto that band's flattest plate.
   Passes if a still frame tells how many powers there are and which are ready, and the emblems look set into the armour.
   - **Round 1, the refill meters** (the owner, 2026-12-01: "We do need to make sure that we build out the remaining functionality
     where it has the refill meter for each power"). Built ahead of stages 2 and 3, without the emblems yet. The data: the left hand's
     gesture powers as the wheel holds them (`game/PowerWheel` `ArmMetersNow`: one per gesture with a power in the gestures' order,
     each `1 - cooldown`; one on ME2 and ME3, whose powers share one cooldown, as far as the slowest has recharged; none while no
     gesture tile is equipped). The probe puts them in the header it sends (`ArmShellHeader` grew `meters`, `fill[9]`, `since[9]`:
     the seconds since each was ready again, from the probe's own edge; `mevr armfx shell meters a,b,..` sets test fills, `meters off`
     the wheel's again; the 12-byte header of the earlier dumps is `kArmShellHeaderV1`, which `mevr-vfx-preview` still reads, and
     `--meters` / `--since` there set them on a frozen frame). The host (`ArmLayout` in `core/vr/VfxDash.cpp`, layer `kSkinBands`):
     the arm between the streams' start and the wrist cut into a band per power, the hand's end first; each band's energy refilled
     from its shoulder end toward the hand as far as its power has, the rest an empty channel's glimmer (1.2%: 5% showed as a quarter
     of the full light, because the full skin saturates the tone curve: `1 - exp(-e)`), a dark centimetre between two bands, a bright
     front at the refill's edge, and a surge running down the band in half a second when its power is ready again; each band in its
     zone's colour (the middle's, blended with the next over a sixth). Every layer takes the meter's level (the veins' three ribbons,
     the knots by its square, the plate light, the wisps, the mist, the room lights). On frozen frames of round 12's heavy armour: the
     shared meter reads at once (0% a dark arm with a glimmer; 50% lit from the shoulder to the elbow, the front there, the forearm
     dark); several bands read less at once in the back pose (their gaps are thin against the veins' own pools).
   - **In the game** (ME1 fake headset, 2026-12-01, `run-meters-le1`: qa-combos' `le1-biotics-audit` Soldier with the six biotic
     powers at UNC20, the Biotics tile equipped through the wheel's console, the back pose): the probe got the wheel's six meters
     (Lift, Throw, Singularity, Barrier, Stasis, Warp), all 1.00; `mevr powerwheel biotic shield` cast Barrier and its meter read
     0.02, 0.15 four seconds on and 0.96 at 45 s (its cooldown is longer), the other five 1.00 throughout; the arm showed its band
     (the fourth from the hand, about the elbow) dark between lit ones and refilling. A console Lift was refused in that pose (no
     enemy in view of the hand or the gaze): Barrier needs none. Still to do for the stage: the emblems; a band that drains reads in
     motion more than in a still (the judge's round next); one meter in six is about 9 cm of the arm.
   - **Round 2, the emblems** (the owner, 2026-12-01: "start on the biotic power refill level on the arm like the concept art I
     showed"). First as hexagonal plates lying on the armour in each power's band, the game's icon in a ring filling as it
     recharges. The owner on those: "the icons were somewhat hovering and were further into the forearm and hand. What you created
     looks pretty sloppy so far" (plates of uneven size up the whole arm, two touching by the elbow). Then capsule badges in two lists (forearm, hand): the owner, 2026-12-02: "please follow the concept art where it just has
     the icon and the fill. You added a border and container ... The location on the body is significant, since it acts like
     'zones'". Then one badge at each power's zone along the arm: the owner, "It has them somewhat grouped on the hand and forearm. Yours is
     somewhat haphazardly placed". Now **two groups** as in the concept (`AppendEmblems`): the first half of the powers a row across
     the forearm (along 0.58), the rest a row across the back of the hand (1.22; three or fewer all on the forearm), 3.6 cm apart
     over the arm's face, each badge 4.6 cm wide, the group's middle the point there most facing the eyes when the badges first
     show, kept as the arm turns, moved to the side in view after a second turned away. Before that (`vr::vfx::Emblem`, the
     renderer's `EmblemVS`/`EmblemPS`): **each power has a zone** of the forearm and the hand (`ArmLayout`: from just below the elbow, along 0.15, to the knuckles, 1.40, the hand's end first; the
     meter bands are these zones, the upper arm full and unmetered, blending in over a tenth of the arm), and its **badge at its
     zone's middle**, hovering 0.8 cm over the armour and facing the eyes: just the power's icon (the game's own, from a 3 x 3 atlas
     painted by `power_icons`) and beside it a ")" arc round its right side, lit from the top as far as the power has recharged,
     its front bright; the icon bright and breathing when ready, dim while it recharges; a flash when ready again; no container,
     only light. Its spot is the shell's point there most facing the eyes when the badges first show, kept as the arm turns, moved
     to the side in view after a second turned away. The header grew `icon[9]` and `seconds[9]` (`mevr-vfx-preview --icons
     --seconds`; the count is no longer drawn: the owner's "just the icon and the fill").
   - **Round 3, the badges concept's placement** (the owner, 2026-12-02: "I think they should be on top of the armor and are angle
     aware, so they will not just be a flat circle when I'm looking at them. The problem I see right now is just the lack of
     cohesion between the icons and the biotic veins", then: "Overall I don't think I'm satisfied with the veins. But I want you to
     just attempt to completely emulate the first concept art. Start with the icon placement first"). The first concept art is
     `concept/biotic-arm-badges.png` (1672 x 941). **Its measures** (pixels; the forearm from the elbow about x 460 to the wrist's
     band about x 1010, 340 px across near the elbow and 170 at the wrist; the hand from the wrist to the knuckles about x 1290,
     about 300 px across): three badges in a **column round the forearm**, centres (640, 455), (725, 560), (650, 690), so a third of
     the way from the elbow (0.33, 0.48, 0.35 of the forearm on the screen: **the middle row a step further toward the wrist**), at
     about -48, -7 and +40 degrees round the arm from the side the eye sees (rows about 45 degrees, 3.7 cm, apart); three in a
     **column across the back of the hand**, centres (1215, 395), (1240, 490), (1230, 605), their icons 0.56-0.63 of the way from the
     wrist to the knuckles (along about 1.21), from the little finger's side (top) to the thumb's (bottom), rows 105 px (a third of
     the hand, about 3.2 cm) apart. A badge is about 55 px tall (a sixth of the forearm's width, about 1.7 cm), its icon about 45 px,
     the whole badge (icon, the count, the arc) about 150 px long, upright and along the arm toward the hand; the colours by row
     (forearm: cyan-blue, blue, magenta; hand: violet, blue, violet-magenta). **Built** (`AppendEmblems`): the columns at along 0.34
     (odd rows 0.48) and 1.15 (odd rows 1.17; first 1.22, which on ME1's fist put them on the knuckles' rim), rows 3.7 and 3.0 cm
     apart across the arm's back, the forearm's column 0.8 cm toward the little finger's side (the face the eye sees of an arm held
     before it), the first row on the little finger's side, each badge 2.0 cm tall (3.0 cm wide: icon and arc, no count yet),
     **lying on the armour** 1.5 mm off it (`EmblemVS`: its +x along the arm, its +y round it, four strips bent to the armour's curve
     measured at the badge), turned round only where it would read upside down (a 0.25 margin). Each badge's place is **on the arm's
     cross-section** each frame: the surface's points within a band of its row's `along` (wider where the mesh is sparse: ME1's medium
     armour has six points about the forearm's middle, one at 0.7, so snapping to vertices scattered them), its back from the marks'
     normals, the badge's height and normal blended from the points near its line across the back, never a finger's point (the
     shell's fingers are the mod's bones, not always the drawn fist's curl: badges there hung off the fist). **The host's bug** (gotcha
     `vfx-frame-field-not-cleared`): `plugin/Vfx` never emptied the frame's badges, so they hung where the arm was when the skin came
     on, every later frame's dropped, since the badges came in (e4455083): the "hovering" and "haphazard" badges of rounds 1 and 2
     were partly that; the preview (one frame) never showed it. `layers` 8 (`mevr armfx shell on 1 0.3 skin 8`) draws the badges
     alone (the owner: "temporarily disable the veins so you can better judge the placement"); the host logs each fresh choice
     (`vfx: badges placed by the arm's back at ...`, each badge's place and how it faces the eye). **The test poses' wrists**
     (gotcha `test-pose-wrist-bent`; the owner: "the angle of the hand is complete bent ... look at the top of the wrist, right now it
     looks somewhat twisted inward"): measured from the dumps, every scripted pose had the hand 100-170 degrees off the forearm's
     line (the IK puts the elbow low at the side, the forearm rising 45-60 degrees; the recording's hand pointed ahead);
     `tools/arm-pose-solve.py` turns the recording's left grip onto the forearm's line (`top`: the back of the hand to the eye), and
     two steps in the game took the wrist-top view, the concept's push, reach and side under 1.5 degrees (twist 11-12 degrees in the
     first two, 26-35 in reach and side). **Judged**: round 1 (in the game, before the cross-sections and the host's fix) 2/5: the
     hand's column on the knuckle rim and floating off the fist, an outer forearm badge edge-on, badges a fifth small. In the game
     after them (ME1, `run-wrist2`, session `2026-12-02_07-02-53-wrist3`): the wrist-top view shows the forearm's three in the
     concept's staggered column and the hand's three across the back of the hand; the push pose the hand's three and the forearm's
     near the elbow. Round 2 judged that 3/5 (both groups in place and on the surface, nothing floating, the wrists natural; the
     hand's row slanting toward the cuff, the forearm's showing two stacked at the frame's edge in the concept's pose). So: the hand's
     row is measured along **the hand's own line** (its wrist's points to the back of the hand's far ones; the rest pose's `along`
     runs on the forearm's line and crosses the hand on a slant), at 55% of the way from the wrist to the knuckles (odd rows 59%),
     2.4 cm apart; the forearm's column at along 0.45 (odd rows 0.54), its middle between the forearm's own back and the way the
     back of the hand faces (the concept's badges face the eye with it), no skew; and every row of a group takes the group's middle,
     back and thumb's side (a row a step on took its own middle, and the hand's first two met).
   - **Round 4, a triangle, hovering and layered** (the owner, 2026-12-02, on round 3 in the game: "You're getting closer. I think
     the forearm badges are in a straight line orientation with how you implemented them however the concept shows them slightly in a
     triangular formation to better use the real estate. Also I think the badges should be slightly 3d and hover a few cm above the
     surface"). The forearm's rows 2.8 cm apart across the arm, the middle 0.13 of the forearm (a badge's length) on toward the
     wrist, tucked between the outer two (column at 0.42, middle 0.55). Each badge **hovers 2 cm** over the armour, parallel to it
     (`Emblem::hover`; 2.5 cm hung the hand's outer two past its edge), drawn in **three layers** (`EmblemVS`, `kEmblemLayers`): its
     light pooled on the armour under it (a soft ellipse half again its size in its colour, fuller as it refills, flaring with the
     flash: what tells the eye it floats), the arc at the hover, the icon 6 mm above the arc (real depth between them in the headset's
     stereo). The forearm's places come from a **circle fitted** to its cross-section (Kasa's least squares across the arm's back;
     the badge `side` metres round it, its normal the circle's): blending the few vertices of ME1's medium mid-forearm, mostly plate
     edges, turned the third badge's normal away from the eye (facing -0.19); the hand, densely meshed and flat, keeps the blend.
     Then (the owner, the same hour: "Let's drop the hover to half of what you're doing") **1 cm**.
   - **The palm's side** (the owner, 2026-12-02: "When the hand is fully open and facing me I what to then show the icons in the same
     space but now projected on the open hand and wrist"). The header grew `open` (0 a fist .. 1 open: the left controller's grip and
     trigger let go, capped at 0.6 while the thumb rests on the stick or a button where the controller can tell, so a relaxed hand
     on a Touch controller doesn't count and a lifted thumb does; host and mod deploy together). The host turns the badges to the
     palm's side while `open` >= 0.85 and the hand's palm-marked points (`dorsal` < -0.4) face the eye at 0.45 or more on average,
     and back once `open` < 0.6 or that falls under 0.25 (apart, so it doesn't flicker), fading in over 0.2 s at each change: the
     same columns, the forearm's on the inside of the wrist (along 0.72, middle 0.82), the hand's across the palm (50% of the way to
     the knuckles), every place taken from the palm's marks instead of the back's, the first row still on the little finger's side.
     ME1's drawn left hand stays the animation's fist when the grip is let go (`fingers`: curl 0 adds nothing), so the open hand is
     the player's, not yet the drawn one's. The test pose `palm` (`tools/arm-pose-solve.py solve ... palm`: the palm toward the eye).
     The owner on the first palm frames: the inner forearm's column "too low" (the outer forearm's, briefly moved to 0.60 by a
     misreading, is back at 0.42: "The outer forearm looked better before"): now at along 0.86 (middle 0.94), just below the cuff,
     2.1 cm apart across the narrower wrist (2.8 put one edge on). **The arm's back**: the probe marks each shell
     point with how much its normal in the armour's **rest pose** faces the back of the left hand there (`ShellPoint::dorsal`, in what
     was padding, with the header's `kShellDorsal`; the back across the skeleton's finger roots, its sign checked once against the
     drawn palm: log `armfx shell: the arm's back from the rest pose ...`), so a turned wrist moves nothing: the badges are on the
     forearm's top and the back of the hand, as the concept's; a shell without the marks (the dumps before 2026-12-02) takes the side
     facing the eyes when they first show. The veins are not changed in this round.

## The badges, v1 (2026-12-02)

The owner, 2026-12-02: "Let's save what you're done as a v1. I have new concepts to likely make the easier and more simplified."
v1 is git tag `biotic-arm-v1` (local; at 3b8bfd86). What it is, for comparing or going back:

- **Where** (`core/vr/VfxDash.cpp` `AppendEmblems`): the first half of the gesture powers in a triangle round the forearm's back
  (rows 2.8 cm apart across the arm at along 0.42, the middle a badge's length on toward the wrist at 0.55), the rest in a row
  across the back of the hand (55% of the way from the wrist to the knuckles along the hand's own line, 2.4 cm apart; three or
  fewer powers all on the forearm), the first row on the little finger's side. With the player's hand open (`ArmShellHeader::open`)
  and the palm toward the eye, the same on the palm's side: the inside of the wrist (0.86 / 0.94, 2.1 cm apart) and across the
  palm, faded in at each change. The arm's back from the rest pose's marks (`ShellPoint::dorsal`), so a turned wrist moves nothing.
- **How** (`plugin/VfxDraw` `EmblemVS`/`EmblemPS`): each badge 2 cm tall and 3 cm long, parallel to the armour and bent to its
  curve, hovering 1 cm over it in three layers (its light pooled on the armour, the refill arc, the icon 6 mm above the arc); just
  the game's icon and the arc, its fill from the top, a flash when ready again. The veins (stage 1) unchanged; `mevr armfx shell on
  1 0.3 skin 8` draws the badges alone.
- **Checked**: in ME1 on the fake headset (sessions `2026-12-02_07-25-32-wrist4` and `2026-12-02_07-45-37-palm`); the last two
  changes (the forearm's triangle at 0.42 and the palm's column at the wrist) offline on those runs' frames. The judge: 2/5, then
  3/5 before the triangle, the hover and the palm side. Test poses solved straight (`tools/arm-pose-solve.py`).
- **Open in v1**: ME1 draws the left hand as the animation's fist with the grip let go, so the palm's row sits over curled fingers;
  the game's health readout sits on the back of the hand above the hand's row; with the arm pointing away the badges read sideways.
- **Its frames and dumps** (local, gitignored): `concept/biotic-arm-v1/` (the in-game sheets, the four poses offline, each pose's
  dump and bare frame for `mevr-vfx-preview --arm <dump> --frame <pose>-bare-left.png --json <pose>-bare.json --layers 8`).

## v2: the line and the strands (2026-12-02)

The owner, with two photos of his own left arm wrapped in orange energy, palm up and back up (local: `concept/biotic-arm-line-palm.png`,
`concept/biotic-arm-line-back.png`): "This is the tech color scheme, but this is the new placement. Just in a line. The energy going
around my arm in the same pattern." **The photos' measures**: six badges in one line down the middle of the side facing the camera,
from the middle of the hand (palm or back) through the wrist down the forearm to about a quarter of it from the elbow, evenly spaced
(about 5 cm on the arm: their screen spacing 115-155 px grows toward the elbow, as perspective does), each reading across the arm
(the text horizontal with the arm running up the picture), its arc on the top right, a countdown to its right; strands of light
spiralling round the arm from the elbow to the fingers, crossing, looping round the badges.

- **The line** (`AppendEmblems`, v2): stations down the middle of the side (the hand's own line from 55% of the way to the knuckles
  back to the wrist, then the forearm's fitted round every 0.06 of `along` to 0.10 from the elbow), smoothed; the badges 5 cm apart
  along it from the hand's end (closer where nine wouldn't fit), each hovering 1 cm as v1, its +x across the arm and its up toward
  the hand (`EmblemVS` now bends it across its width). The side: the arm's back, or the palm's with the hand held open toward the
  eye (v1's rule).
- **The strands** (`AppendSwirl`, layer `kSkinSwirl` 16; the probe's default layers are now `kSkinSwirl | kSkinBands`, v1's veins
  `kSkinChannels` kept): the arm a cross-section every 0.06 of `along` (its middle, its back from the marks, its half-widths across
  the back and the thumb's side, the outer tenth left out), six strands half a turn or so a forearm, alternate ones the other way so
  they cross, 0.4-1.2 cm off the armour, the weave turning slowly round the arm, swells flowing toward the hand, a soft glow round a
  thin hot core, each smoothed along its length (the cross-sections' corners kinked the first ones into a net), faded out behind the
  arm (ME1 has no depth). The badges' own look (the arc on the top right, the countdown) and the loops round them are the next stage.
- **On ME2** (the owner, 2026-12-02: "Let's first implement the new asset into it"; session `20261202-090456-...-LE2-v2-arm`, Save 4's
  Freedom's Progress, qa-combos' `le2-adept-biotics` Adept, the Biotics tile equipped): `ArmMetersNow` gives a badge per gesture power
  on every game now (ME2 and ME3 had one shared band; each badge shows its power's cooldown as the game reports it, the shared one
  until research/107's per-power cooldowns). ME2's skeleton gives the arm's back marks (`the arm's back from the rest pose agrees with
  the drawn palm (237 of the hand's points)`, the sleeve `HMM_ARM_SHPa_Slv_MDL`), the test poses solved straight on ME2's arm in two
  steps (under 1 degree; the reach's twist 24), the line down the back of the hand and wrist with ME2's own icons, and ME2's drawn left
  hand is open: in the palm pose the line is on the palm and the inside of the wrist, as the owner's palm photo has it.

## Round 5: motion, arcs and mist, with ME1's diffusion kept (2026-12-02)

The owner, on the strands: "do these 'wisps' animate at all? behave like something like clouds/energy lightning while on the arm?",
then yes to crackling arcs, rolling mist and a livelier flow; then, on the first try: "I do like the diffusion on the strands in the
original gif you sent me for me1 ... make sure that will still be retained", and "Me1 looked pretty okay before ... Maybe me2 is too
dark so it's not helpful" (ME2's capture spot at Freedom's Progress keeps the arm in shadow: any light on its near-black armour read
as flat violet paint).

- **Kept from before round 5** (`AppendSwirl`): each strand's steady glimmer along its whole length (`0.16 + 0.22 noise`, swelling a
  little in patches flowing toward the hand), its halo `0.24` of its light (`+ 0.08` of its pulses), its core `0.36`, the armour lit
  under it every fourth point (`0.020` of its light, 2.8 cm), the 44 fog glows round the arm (`0.016`, 4.5-10 cm), the wisps lifting
  off it: all fully bloomed. That bloom and halo are the diffusion the owner likes; round 5's first try (patchy glimmer, the halo round
  the pulses only, none of the weave bloomed, 20 dimmer aura glows) lost it.
- **Added**: the weave turns about twice as fast and its light runs faster; a surge (a band of light from the shoulder's end to the
  hand, every 2.6 s at 0.85 m/s); arcs (15-point fractal bolts jumping across the weave in flurries, a fork off some, a flash on the
  armour under them, never across the badges' line); round 5's rolling mist (14 billowing bands, opacity `0.35`, and 16 wisp puffs,
  `0.40`) as a thin layer on top.
- **A partial bloom** (`Sprite::bloom` / `Trail::bloom`, 1 by default): the share of an element's light that blooms. `plugin/VfxDraw`
  packs an element between 0 and 1 twice, once in the bloomed range at that share of its opacity and once in a range drawn into the
  effect after the bloom (pass 2b) with the rest (the effect's blend is premultiplied, so the halves add to the whole). Only round 5's
  mist uses it (`kMistBloom = 0.30`): at full bloom its bands smothered the strands' diffusion.
- **Judged**: ME1 offline over `concept/biotic-arm-v1` beside the clip the owner liked (same pose, times and crop; the scratchpad's
  `r5.sh`); ME2 in game in a bright scene, Lazarus' shuttle bay (`tools\le2-halcyon-run\load.ps1 -Fixture lazarus-90`, the Vanguard's
  Biotics tile; session `20261202-191351-442-LE2-armfx-bright`): the strands keep their diffusion and the armour's plates and weave show
  through, no flat violet. **Judge ME2's look in a lit scene**, not at Freedom's Progress's spot.
- **The armour lit by it** (the owner, 2026-12-02: "act as a type of light source and partially illuminate the armor underneath"; "This
  looks good"): `Sprite::lights` (Points): the dot lights the game's own colour under it, `colour * (kLitFloor + kLitGain *
  sqrt(scene))` (0.10, 7; `plugin/VfxDraw` SpritePS, the square root reading the linear colour about as the eye sees it), and where the
  game gives depth only on what lies within 5 cm of the dot's own depth (the armour, not the floor past its edge). The strands' light on
  the armour (`AppendSwirl`'s `glowOn`: 6.5 cm every 1.6 cm, `0.090` of the strand's light without its rim, only where the arm faces
  the eye, as ME1 gives no depth to keep it off the ground) and the arcs' flash under them (5 cm, `0.10`) are lights, blooming 0.2
  (`kSurfaceBloom`: fully bloomed, the blur took the plates and seams they light away). Alone it lights ME2's plates, edges and weave and
  ME1's folds violet; under the strands and mist it reads as a lit sheen. `vfx-preview --only lit`, `--flat-light` (the old glow, to
  compare), `--lit-size k`, `--lit-gain k`.
- **Next, possible**: the arm's shell (its normals) lit by the pulses, the surge and the arcs, with a sheen on glossy black.

## The Tech tile's arm: the omni-tool with the same badges (2026-12-02)

The owner, 2026-12-02, on the tech powers: the Tech tile shows the omni-tool on the arm, with the same countdown timers as the
biotics. With the Tech tile equipped (`power_wheel::ArmMetersNow().tech`, from `gBioKind`), `game/ArmFxProbe` sets `kShellTech` in
`ArmShellHeader::flags` (a spare bit; no ABI change) and calls `omni_tool::Request()` each tick while the skin shows (ArmFxProbe ticks
before the world screens, which tick `game/OmniTool`): the game's own gauntlet on the forearm, on every game. The host's
`AppendArmSkin` then draws only the badges, whatever the layers ask for: no strands, mist, arcs or lit armour. Each badge gets
`Emblem::palette = kTechPalette` (the frame's palette set to `TechPalette()`), and `plugin/VfxDraw` tints it with that palette's
bright instead of the arm's zones. Icons, arcs, the game's seconds and the flash when a power is ready again are unchanged.

- **Test without a tech class**: `mevr armfx shell tech on|off|auto` (the status's `look:` line says which, and why);
  `vfx-preview --arm ... --tech` offline. ctest `mevr-tests` (ArmShellTests): tech gives the badges alone, all on `kTechPalette`.
- **Checked on ME2** (fake headset, session tag `armfx-tech`): a scratch qa-combos spec, le2-engineer-tech on the lit
  `lazarus-90-shuttle-bay` fixture, then `mevr powerwheel tech on` and the Tech tile picked and equipped. In the replayed top and palm
  poses the gauntlet was on (`mevr omnitool state`: on, 2 then 3 made), and five badges (Overload, Incinerate, Cryo Blast, AI Hacking,
  Combat Drone) read on it, the dark disc behind each keeping the icons legible on the bright orange. With the look forced off, the
  biotic strands came back and the gauntlet faded by its own lifetime. ME1's gauntlet goes through the same `omni_tool::Request`
  (already used by the power wheel) and was not run for this.
- **Contrast on the gauntlet, deferred** (the owner, 2026-12-02, after the in-game shots: good enough for now; few players may
  pick a tech class): the badges are tinted the gauntlet's own orange, so the arcs read weaker on it than on dark armour. The levers,
  if it comes back: near-white icons and lit arcs (the unlit arc kept orange); a darker, wider plate (`backing` 0.85 out to r 1.45,
  from 0.55 to 1.35); a dark outline round each glyph (the icon atlas sampled at eight offsets about 0.045 of its cell, written as
  layer 2's alpha); a higher hover, so in stereo the badges float in front of the hologram. The composite darkens the scene by the
  effect's alpha before adding its light (`CompositePS`: `lit * (1 - effect.a)`), so a plate or outline does cut into the gauntlet.
  To compare them offline you need a frame of the gauntlet with nothing of ours drawn: the Tech look forced on with layers 0
  (`mevr armfx shell tech on`, then `shell on 1 0.3 skin 0`). With the skin off, the world screens' tick puts the gauntlet away
  ("the screen closed").

## The new design by default (2026-12-02, the owner in the headset)

The owner's "We need to turn them on by default" (2026-12-02) meant this arm, but the change (500b2c42) turned on the first
overlay (`armOverlay`), so his left arm showed the floating badges of 2026-12-01 while the new design stayed behind the console's
`armfx shell on`. Turned on live in his game (`mevr armfx shell on 1 0.3 skin 24`, `armOverlay = 0` in his settings for the
session): "keep everything about the new design. It looks great. The only thing is when we turn off biotic, we should not be seeing
the biotic left arm. It should go back to its default state." Also: "the biotic ability that it looks like is on my arm right now
looks kind of cool, so I'd like to be able to test both" (the first overlay's energy by the gaze).

- **The player's arm** (`game/ArmFxProbe` `Tick`): game/PowerWheel asks for the skin's layers each tick (`ArmMeters::shellLayers`),
  only from `TickBiotics`, so only while a gesture tile is equipped, Shepard on foot, the left grip tracked and `armOverlay` on;
  whatever the lock is doing (the wheel open, the gun in both hands), the arm stays. The probe draws the shell of what Shepard
  wears with those layers at strength 1, 3 mm out (as judged), the Tech tile's look as before; the console's `shell on` test
  wins. No tile: nothing sent, the host forgets the dots (the arm as it is).
- **Which arm** (`core/vr/ArmOverlay` `Choose`, tests `TestChoose`): `[PowerWheel] armEmblems = new|old|off` (new: kSkinBands on
  the shell; old: the floating badges by the gaze), `armEnergy = new|old|both|off` (new: kSkinSwirl; old: `EvaluateHand`'s
  `arm` by the gaze; both). Defaults new and new. `mevr powerwheel arm emblems|energy <x>|default` for the session.
- **No shell** (`arm_fx_probe::PlayerArmReady`: false once a load found none for the worn mesh; an armour outside `shell-all`'s packages): the first overlay stands in for whatever was asked of the new design. The probe checks
  the worn mesh once a second meanwhile, so another armour gets its try.
- **Cost** (from sections 9-10's numbers, not measured again): posing 800-1,400 points 0.07-0.14 ms of the game thread a tick, the
  skin 0.16-0.26 ms of the render thread an eye for the dots alone, more with the strands; the probe's own status read 0.38 ms a
  tick in the owner's game with the strands and an emblem. Shown the whole time a tile is equipped, so worth a perf capture
  (skill perf-measurement) before release.
- **Not yet:** the shells for players (done 2026-12-03, docs/systems/installer-and-release.md "The arm shells"); ME3's (done, "ME3's arm" below);
  a fade in and out with the tile (the arm appears and goes at once).

## The right arm's shell: the squad wheel's omni-tool watch (2026-12-03)

The owner, of a watch drawn as an overlay quad under the squad's power wheel (the right stick click, docs/systems/powers.md): "it
won't ever look cohesive. We did a lot of work on the biotic effects on the left hand, and you should be able to borrow from
that". So the watch is this note's pipeline on the other arm.

- **The shells:** `tools/rig/Shell.cs` takes `--side left|right` (`Side`; every `Left*` bone name built from it); the right arm's
  file is `<mesh>.right.shell.bin` beside the left's. Built on the dev machine 2026-12-03 with `mevr-rig shell-all <BioGame>
  --game LE2 --out <LOCALAPPDATA>/MEVR/rig/LE2/shells --side right` (105 meshes), LE1's the same (73). ME3's since 2026-12-03 (134 a side, "ME3's arm" below).
- **The mod:** game/ArmFxProbe `LoadPieces` (the left's loader made per side) and `TickWatch`: while
  `squad_power_wheel::IsOpen()`, the pieces posed as the left's, only along 0.45-1.30 sent, header `kShellRight | kShellDorsal`,
  layers `kSkinWatch`. `dorsal` is the left's cross product turned for the mirror, checked once against the right grip's +X (the
  back of the right hand in OpenXR); log `armfx watch: the right arm's back from the rest pose agrees with the right controller`.
- **The host:** plugin/Vfx keeps the right arm in a slot of its own (the left's skin and the watch can be drawn in one frame) and
  draws `vfx::AppendWatch` (core/vr/VfxDash): `lights` Points in the Tech palette on the armour between `kWatchFrom` and
  `kWatchTo`, a face on the back of the wrist, an emitter over it with a `Light`; `WatchEmitter` hands the emitter to
  plugin/PowerWheel, whose light leaves from it. The look reads the host's squad-wheel view (its opening, its pick) directly.

## ME3's arm (2026-12-03, fake headset)

ME3 only lacked the files: game/ArmFxProbe, the power wheel's request and the host's draw are game-independent, and ME3's renderer
calls `MevrSeams::EyeEffects` like the others. `mevr-rig shell-all <ME3 BioGame> --game LE3 --game-root <root> --out
<LOCALAPPDATA>/MEVR/rig/LE3/shells --side both` made 268 files (134 meshes a side, 128 meshes without an arm) in 50 s on one
thread, 17 s on six; MEVR Setup runs the same for players.

- **Checked:** `tools/le2-halcyon-run` (`-Game LE3 -RendererPreview`), qa-combos `le3-adept-biotic-gestures` (the Adept in the
  Firebase Dagger quicksave), the Biotics tile equipped from the console, the left hand held up (`make-walk-recording.py
  --hands-at 0.06,0.30,0.30 --hand-pitch 30 --pitch -45 --plan roll@-90:900`). Log: `armfx shell: the player's arm drawn (layers
  24)`, `armfx shell: HMM_ARM_SHPa_Slv_MDL (version 4, 1210 points, 2342 triangles ...; 24 of 24 bones on this skeleton; made from
  a mesh of 110 bones, this one has 110)`, `the arm's back from the rest pose agrees with the drawn palm`; 6,695 points sent. The
  eye showed the six badges along the N7 forearm's plates and the strands round arm and hand, as on ME2. Session
  `20261203-153826-811-LE3-me3-arm`.
- **The first frame's hitch, on every game:** that first arm frame cost 117.8 ms of the render thread (0.53 ms an eye after). The
  badges' icons were painted there: plugin/PowerIcons `Picture` is 9-35 ms an icon on this machine's CPU (`Hologram`, the
  wheels' look, another 6-7), six at once. The power wheel's tiles did the same at its first opening. Since 2026-12-03 every
  icon is painted once on a worker (`power_icons::Ready`, `Want`, `Forget`; the game's own icons through the same, the movie's
  loading locked) and the render thread only uploads a finished picture: a badge's or tile's icon appears a moment after the rest.
  The renderer's warm-up frame also draws an unseen badge, so the emblem pass's first use is paid at load.
  Checked the same way (session `20261203-160323-749-LE3-me3-arm`): the warm-up 19.3 ms at load as before, the arm's first frame
  1.5 ms (was 117.8), 0.50 ms an eye after; the six badges' icons there in the snapshot 8 s later.
- **Not checked on ME3:** the Tech tile's look (the omni-tool), the squad wheel's watch on the right arm, armours other than the
  N7 (the shells exist for every armour `shell-all` found), female Shepard.
