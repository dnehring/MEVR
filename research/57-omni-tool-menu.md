<!-- SPDX-License-Identifier: MIT -->
# 57. The omni-tool menu: every game screen from the left wrist (2026-11-04)

The user, after seeing the equipment and squad screens lose their 3D figure in the room (research/53 section 1): "I actually
want to see if we can make the entire menu system available via omni-tool menu like what the VR mod session was able to
accomplish when looking at the hacking menu for crates", with concept art (a wrist projector, a tab rail on the left: Mission,
Map, Inventory, Abilities, Squad; a large centre panel touched with the right fingertip; a detail panel on the right; the squad
as small holograms on a disc), then: "we do need a menu on the left side to allow selecting all of the different menus".

## 1. What already existed (research/53 section 6)

- The wrist projector: `[WorldUi] wrist` lists the screens projected from the left wrist (`WristPlace`, unfolding, a fan of light
  from the omni-tool's display, riding on the wrist). Until now only `SkillGame`.
- Touch: the right index fingertip presses the game's screens (research/53 section 6.2, `vr::game_pointer`), the laser for the rest.
- Shepard's forearm wears the game's own omni-tool (`game/OmniTool`) while a wrist screen is up.

**The experiment (fake headset, a synthetic replay with the left wrist raised, snapshots 2026-11-04 20:41-20:43,
`wrist = all`, `wristWidthM = 0.50`):** Equipment (`Inventory`), Journal and Map read well projected from the wrist at 0.50 m wide,
the orange gauntlet glowing on the forearm. Opening a second screen with `mevr gui` while one was up stacked panels (several
`MenuBrowser`s, the Codex and the pause menu ending on Halcyon's flat panel): see section 3.

**A lesson paid for with the user's mouse:** with a replay that carries controller poses, a screen that falls back to the flat
panel puts the game pointer on it, and its `SetCursorPos` moved the real Windows cursor with the replay's sway until the replay
was stopped. Replays with controller poses near flat screens need `[Pointer] setCursor = 0`, or none.

## 2. The design

- **Every personal screen goes on the wrist by default.** `[WorldUi] wrist` defaults to `SkillGame, Inventory, XMods,
  CharacterRecord, Specialization, Journal, Codex, Map, MenuBrowser, Options, Save, Load` (an old file's `SkillGame` alone, the
  old default, moves once; the marker is `wristMenuWidthM`). **A screen a use opened** (a locker's equipment: the world UI's
  anchor, research/53) **still stands by what was used**; the bypass minigame always goes on the wrist (`world_ui::OnWrist`). The
  shop, loot, party selection, message boxes and the rest stay in the room. `wristMenuWidthM` (0.70; 0.55 until 2026-11-05) is
  the width of a whole 16:9 stage there; `wristWidthM` (0.30) stays the minigame's frame. Our menu's Comfort > Game screens row
  "Omni-tool screens" (On my wrist / In the room) writes the list or `none`.
- **Larger on the wrist (2026-11-05, the user: "can we make them larger on the wrist display?").** `wristMenuWidthM` 0.55 -> 0.70
  (an old file's 0.55 moves once, marker `figure`; any other value is kept), and our menu's Comfort > Game screens > **Wrist
  screen size** slider (0.40-1.00 m, live: the host places the wrist screen every frame from the mod's state). At the replayed
  wrist's pose (the screen's centre 0.48 m from the eyes, snapshot 2026-11-05 07:48:36): 0.55 m was 60 x 36 degrees, 76 with the
  rail, a list row's text 0.56 degrees tall; 0.70 m is 72 x 45 degrees, 89 with the rail (it grows with the screen's height), the
  text 0.72 degrees (+29%); 0.80 would be 79 x 50, 96 with the rail. Its bottom edge stays `wristAboveM` over the wrist, so it grows
  upward and sideways. [verify in the headset: which size reads best without turning the head; a real arm holds the wrist
  farther than the replay, which makes all of these a little smaller]
- **The rail** (`core/vr/OmniRail`, host `plugin/OmniToolRail`, `assets/menu/omnitool.rml` + `.rcss`): a column on the selected side of
  the wrist screen (right by default since 2026-11-08, section 9), in its plane, as tall as it (`kRailAspect` 0.5625: its current
  360 x 640 canvas), `kGapM` from it; entries Squad,
  Equipment, Map, Journal, Codex, Computer (the main wheel: options, save, load, quit), Close. The screen up lights its entry
  (`ForScreen`: Inventory/XMods Equipment, CharacterRecord/Specialization Squad, MenuBrowser/Options/Save/Load Computer). Drawn by
  a **second RmlUi context** of the main menu's library (`menu::Ui` now lets a second document have a context and renderer of
  its own; RmlUi and the fonts are the first's), in the main menu's style in the omni-tool's orange, the menu's icon decorator
  with new icons (squad, equipment, map, journal, codex, close). Its pointer is `vr::game_pointer::Pointer` on its quad: a ray
  with the trigger, or the index fingertip's touch; its trigger is kept from the game while it's pointed at
  (`omni_rail::OwnsTriggers` in the XInput hook).
- **Opening it:** tap the left wrist (the HUD's wrist piece, where the omni-tool's display is) with the right index fingertip:
  the fingertip coming within 4 cm from farther than 8 cm (3.5 and 7 until 2026-11-05; aimed at the target below the readout,
  section 3), at most every 0.6 s, not while a gun is drawn (the mod's gun
  panel shows), on foot or in the game's screens (`vr::omni_rail::Tap`). Alone it stands where a wrist screen would, 0.26 m
  tall, with an OMNI-TOOL header. It also shows by itself beside any of its screens the game's own keys or wheel opened. A tap
  while it shows, or its Close, closes it and the screens.
- **Opening a screen** (the mod, `game/GameMenuRequest`, through the main menu's request slot, HostServices v19's
  `takeGameMenuRequest`: new `game_menu::Action` values 3..8, unknown ones None on an older mod): the screens' functions are
  declared on `SFXGameModeBase` only (`ShowEquipmentGui`, `ShowSquadGui`, `ShowJournalGui`, `ShowCodexGui`, `ShowMapGui`; LExSDKv2's
  names: no mode overrides them), so in game mode 7 they open only from the game's Flash wheel. The rail therefore **backs out of
  the screen up first**: B (`BIOGUI_EVENT_BUTTON_B`, 13) to the focused panel's handler (`BioSFHandler.HandleInputEvent`, as
  `mevr panel <tag> input 13` does), 4 ticks apart, at most 6 times, until the game leaves mode 7; then calls the screen's
  function with `bShow` on the mode that has the input (on foot or the Mako), as its key would. Asking for the screen that has
  the focus does nothing. Computer is the pause menu's existing path (`ShowMenuGui` on the active mode).

## 3. Open, [verify] in the game

- ~~Whether the backing out leaves mode 7 cleanly~~ **Checked 2026-11-04 on the fake headset** (BIOA_UNC20, replayed wrist poses):
  B sent to the focused panel's handler (`BioSFHandler.HandleInputEvent(13)`) never closed the equipment screen (six tries). A call
  trace of the game's own B (a replayed press, `mevr calltrace 15 handleinput inventory close back exit pop remove leave -update
  ...`): `SFXGameModeBase.GuiKey` -> `BioSFManager.HandleInputEvent` on `MassEffectGuiManager_0` -> `HandleInputEvent` on every
  handler on the stack (`BioSFHandler_SharedIGG` twice, `XMods`, `PCInventory`) -> `BioSFManager.RemovePanel` from
  `MassEffectGuiManager.HidePauseMenu` and `HideBrowserWheel` -> `OnPanelRemoved`. The back-out now calls `GuiKey(13)` on the active
  mode (`SFXGameModeGUI`): equipment -> journal -> map -> squad -> codex -> pause menu -> closed, one B each, the next screen 10-25 ms
  later; the pause menu needed the same back-out (`ShowMenuGui` returns 0 over a game screen). A fingertip press on the rail's Map
  (a replay) went rail -> host request -> mod -> map. The world UI counts a screen taking over inside mode 7 as a new opening (the host
  had kept the first screen's label, so the rail highlighted it). Log lines: `omni-tool: backing out of '<tag>' (B through
  <mode>.GuiKey, n of at most 6) for <screen>`, `world ui: <screen> takes over from <screen>`.
- **The rail alone sits at the controller's wrist, the gauntlet where Shepard's arm puts it** (about 11 cm lower and nearer on the
  fake headset's poses, the arm-length scaling): screens project from the omni-tool's display (`State::emitter`), the rail alone
  doesn't yet (no state is published without a screen). [open]
- The tap's distances on a real wrist; whether the HUD's wrist point is where the player sees the display.
  **The first headset try (the user, 2026-11-05 evening, the 0.1.0 release, PS VR2):** nothing opened, and the log has no tap. The
  user tapped their real wrist with their real finger and "didn't see anything", so didn't know where to tap: the tap's points are
  the controllers' (3.5 cm ahead of the right aim pose, the wrist readout's centre 5 cm off the left grip), not the body's, and
  nothing marked them; the pistol was also drawn for part of it (no tap then). **Since then a target marks it**
  (`omni_rail::TargetPoint`/`TargetLookFor`, unit-tested; host `plugin/OmniToolRail`'s four static images, swapchains named
  `omnitarget-*` in snapshots): a 4 cm button 3.5 cm below the wrist readout (the tap aims at it now), facing the eyes, faint
  orange while the left wrist is raised before the face (within 0.45 m below the eyes and 0.60 m of them across), brighter while
  the right fingertip is within 0.30 m, ME1 cyan with a light tick in the right hand once in tap range, a pressed flash on the tap;
  hidden whenever the tap isn't allowed. The tap counts within 4 cm from farther than 8 cm (was 3.5 and 7). Each reach logs its
  closest approach and why it didn't tap (`omni-tool rail: a reach for the wrist target (#n): closest x cm ...`), so the next
  headset session gives the distances. [verify] in the headset.
  **On the fake headset (2026-11-05 22:37, BIOA_UNC20, `tools/make-wrist-recording.py ... 0 wrist , 6,24`: taps at 16 and 32 s,
  hovers at 6 and 24 s):** the faint look with the wrist raised, the armed look 6 cm beside it (reach logged "closest 6.0 cm ...
  no tap"), the taps opened and closed the rail. **But the target floats about 15 cm above Shepard's drawn left hand** on those
  poses: it is placed at the controller's wrist, and the arm IK draws Shepard's arm lower and nearer (the reach scaling; the
  same gap as the rail's, below). The player aims at the hand they see, so the target (and the tap's two points) belong on
  Shepard's drawn left wrist and right index fingertip, from the mod's bones. Snapshots carry `"omniRail"."target"` (its
  inputs each frame) and layers `omnitarget-*`.
  **On Shepard's drawn arm (the user, 2026-11-05: "I want it to be the wrist target"):** the mod (`game/HudPieces`) sends
  LeftWrist, LeftElbow, RightIndexFinger1 and RightIndexFinger2 (bones 59, 58, 90, 91 on HMM_ARM_MEDb) in tracking space each
  tick on foot while arm IK draws first person, from SpaceBases after arm IK and the fingers (the engine's `GetBoneLocation`
  agreed to 0.01 mm); the host puts the target 30% from the wrist to the elbow, lifted 3.5 cm toward the eyes, and takes the
  fingertip one first-bone length past the index's second joint (`omni_rail::BodyTarget`, `BodyFingertip`, unit-tested).
  On the fake headset (22:51-22:55): the target sits on the back of the drawn forearm just behind the wrist (log `omni-tool
  rail: the tap's target is on Shepard's drawn forearm`); both drawn wrists are about 12 cm nearer the eyes than the
  controllers. The synthetic recording holds the controllers level, which the IK draws as a hand hanging down (the index 14 cm
  below the wrist), so its taps came 17 cm short: whether a real reach's drawn finger lands on the drawn forearm comfortably
  is [verify] in the headset. `[OmniTool] tapOnBody = 0` puts it back on the controllers.
- The rail's size and legibility at 0.42 m (entries 112 dp of a 1000 dp canvas: about 3 cm tall on a 0.31 m rail).
- **The squad member behind the equipment and squad screens: done 2026-11-05 (section 7)**, the game's own figure through a capture
  of its UI world. Below, the earlier hologram idea.
- **The squad as holograms** (the concept art's disc): the equipment and character record's figure lives in the game's UI world
  (research/53 section 1). A scene capture inside that world, shown on a disc beside the wrist screen, is the route
  (`game/SceneCaptureRig`, as the galaxy map's window does); not built.
- Party selection (choosing the squad) exists only on the Normandy and at missions' starts (`PartySelect`, in the room).

## 4. The squad holograms (the concept art's disc): the approach (2026-11-04)

- **Why not a capture of the UI world.** `BioUIWorld` (SFXGame) is a separate engine world: a native `m_pWorld` pointer, its own
  camera actor (`m_pCameraActor`), the pawns it spawned from the party (`m_mSpawnedPawnMap`), its own post-process chain. A scene
  capture renders with its scene's main render, and the game renders the UI world only while a `bFullScreen` panel is up, which the
  world UI clears to keep the level. Drawing the UI world into a texture of ours would need native calls not mapped yet (Ghidra was
  locked by another session).
- **The game's own hologram effect.** Every character material has a `CombinedEffect_EMT_HoloWipe` variant (e.g.
  `EffectsMaterials.Users.HMM_ARM_MASTER_MAT_USER.CombinedEffect_EMT_HoloWipe` in every armour and head package), the
  `EEffectsMaterialType` value 30 (`Engine.BioEffectsMaterials`), switched on a pawn by `BioPawn.SetEffectsMaterialType` and
  `SetFractionOfEffectsMaterialEnabled` (and on `SkeletalMeshActor`): how ME1 turns characters into holograms (comm calls, VIs).
- **The plan:** a miniature copy of the party member the screen shows (Actor.Spawn with the real pawn as its `ActorTemplate`, so its
  armour and headgear come along; collision and physics off; `SetDrawScale` about 0.12, ~20 cm), switched to EMT_HoloWipe, standing
  on a disc beside the wrist screen, rendered by the game in the level in both eyes. Open: whether a template spawn of a BioPawn
  brings its appearance and stays inert (no AI, no squad), its pose while the GUI modes freeze non-player actors (`bPlayersOnly`, the
  omni-tool's lesson: its components may have to ride on Shepard's pawn), and following the wrist each tick.
- **The template spawn crashes the game (2026-11-04 23:05, fake headset, BIOA_UNC20, the equipment screen up in mode 7).**
  `mevr holo spawn 1 0.12` (Actor.Spawn on the controller with SpawnClass = the squadmate's class and ActorTemplate = the
  live squadmate) ended the process with an access violation in ucrtbase.dll (offset 0x17645, a memory copy; WER event 1000),
  before any line of the spawn's report and without crash breadcrumbs (WER took it first). A live actor isn't an archetype:
  Spawn copies its properties (arrays, components, controller links) as if it were one. **Don't spawn from a live pawn.**
  Next routes to try: the game's own UI-world spawning (`BioUIWorld`'s pawn map is filled from the party's appearance;
  how is [verify] in the decompile), or a `SkeletalMeshActor` spawned bare whose components get the squadmate's meshes
  and materials (body, head, hair) copied by assignment. Whether mode 7 mattered is open (try on foot first next time).
- **Decision (the user, 2026-11-04): what the game provides.** One figure, the party member the screen shows (as the game's own
  Equipment and Squad screens show one), changing when the screen's selection changes. No new squad UI for now: the concept
  art's whole squad on the disc (the selected member brighter) and picking a member by touching a hologram wait.
- **The experiment's verbs** (`game/HoloProbe`, a dev tool): `mevr holo spawn [self|n] [scale]`, `mevr holo effect <type>
  [fraction]`, `mevr holo scale|move|info|clear`.

## 5. The game's own art: the GFx reader, rasterizer and fonts (2026-11-04)

The owner rejected hand-drawn imitations of ME1's look for the rail (geometry, fonts, bulk, icons, colours all off) and chose
the game's own Scaleform art, read from the player's install at run time. Nothing from the game is committed or shipped: the
library only reads bytes it's handed, the tool's PNGs and TTFs stay in a scratch folder, and the tests build their movies
byte by byte.

**What exists** (game-independent, `src/core/gfx`, in the host's source list and the tests'):
- `Swf`: `Movie::Parse` over an uncompressed `GFX`/`FWS` byte span (a compressed `CFX`/`CWS`/`ZWS` fails with a message: no
  zlib in the project). Shapes (DefineShape 1-4: solid, linear, radial and focal gradients, bitmap fills recorded, LINESTYLE2,
  new style tables), **morph shapes** (DefineMorphShape/2, `MorphAt(ratio)`), sprites played into per-frame display lists
  (PlaceObject 1-3 move/replace/matrix/colour transform/ratio/name/clipDepth/visible, filters and blend modes parsed past,
  RemoveObject/2, FrameLabel), DefineScalingGrid, ExportAssets, **ImportAssets/2**, DefineEditText bounds, DefineFont2/3.
  `FrameOf(sprite, label)` (0-based), `Exported(name)`. Bounds-checked reads; a bad tag is counted and skipped.
- `Raster`: exact-area coverage (signed-area accumulation, written from the math), nonzero per fill style from the
  fill0/fill1-oriented edges, curves flattened to 0.05 px. One style table's fills are added up before they meet the
  canvas, so two fills sharing an edge leave no see-through seam. Strokes (round/bevel/miter joins, round/square/no caps,
  at least 1 px). Clip layers mask the depths above them (fills only, as Flash) and never paint; nested clips intersect.
  `Render(movie, id, frame, scale)` (tight bounds + 2 px), `RenderFit(movie, id, frame, w, h, insets)` (a nine-slice from
  DefineScalingGrid, else the insets; `FitOptions::cornerScale` scales the corners), `Bounds`, an outer
  `ColorTransform` in the options. Images are premultiplied RGBA8, R in the low byte.
- `SwfFont`: `FontAsTtf(movie, fontId, family)` builds a TrueType file (cmap 4, glyf/loca long, head, hhea, hmtx, maxp, name,
  post 3, OS/2 v4, kern format 0) from the glyphs U+0020..U+007E plus what the font has of U+00A0..U+017F (`everyGlyph` for
  all); quadratic edges map straight to on/off-curve points; outer contours clockwise, decided once per font from the
  fill1 convention; checksums right. `Fonts(movie)` lists them.
- `tools/gfx-dump` (`mevr-gfx-dump`): `list`, `render`, `frames` (every labelled frame stacked), `fit`, `shape`, `uses`
  (where a character is placed, with its colour transform), `font`, `sample` (FreeType draws text from the TTF);
  `--bg=RRGGBB`, `--alpha=N`.

**Verified on the player's movies** (copies in a local scratch folder; PNGs looked at, not kept):
- All four movies parse with 0 bad and 0 unknown tags: GFx version 8, stage 1280 x 720, 30 fps. The mix: DefineShape 1-4,
  many DefineMorphShape/2 (101 + 42 in PCInventory), DefineEditText, ImportAssets2 (`$AeroLight`/`$BioMass` from
  `gfxfontlib.swf`, the Xbox button icons from `Xbox_ControllerIcons.swf`, `MainController` from `mainController.swf`),
  CSMTextSettings, DoAction/DoInitAction, and Scaleform's DefineExternalGradient (1003; ignored: every gradient fill still
  carries its own stops) and one DefineExternalImage2 (PC_Journal's only bitmap fill, shape #106).
- **PC_Journal's `leftTab` (sprite 59, 260.9 x 41.1 px, no scaling grid)**: 45 frames, labels (0-based) primaryNormal@0,
  grow@1, primaryMouseOn@9, shrink@10, primaryMouseOff@19, selected@20, deselectShrink@21, deselected@24, selectedNormal@25,
  selectedGrow@26, selectedMouseOn@34, selectedShrink@35, selectedMouseOff@44. Normal is shape #42 (dark teal gradient, a
  light blue accent stripe on the bevel), mouse-on #48 (orange gradient) with morph #49 (the yellow accent), selected
  #51/#52, selectedNormal #54/#55, selectedMouseOn #56/#57 and the tweens are **morph shapes**: without DefineMorphShape
  half the states drew nothing. All 13 render as the game's (teal, orange on mouse-on, lighter teal when selected,
  gradients included). Fitting it to the rail's 324 x 64 keeps the bevel's angle with insets left 50, right 15, top and
  bottom 0 and `cornerScale` 64 / 41.1 (only the straight middle stretches); vertical insets bend the diagonal (any
  nine-slice does), a plain stretch skews it.
- **PCInventory**: #324 (DefineShape4, 576.5 x 282.3) is the item list's frame with its double blue outline and gradient
  well. Sprite 517, the whole equipment screen (90 frames, four clip layers, `detailmaskleft` among them), renders with its
  panels and icons, the clip layers' red and green rectangles never painted, its details frames clipped. **#510 (306.4 x
  324.3) has alpha 0 in every colour** (gradient stops and lines) and is placed once (sprite 517 frame 76) with no colour
  transform: it is invisible in the game. `--alpha=255` (`RenderOptions::color.aa`) shows its geometry; the earlier Python
  sheet showed it only because it dropped alpha.
- PC_MainWheel #29 is the squad figures icon.
- **Fonts.gfx**: three DefineFont3 (flags 0x8c: layout, wide offsets, wide codes; EM 1024 x 20): 1 `Biomass_jpn` (7255
  glyphs, ascent 1024, descent 205, leading 205, 6690 kerning pairs), 3 `Tigensu_jpn` (7345, 1040 / 188 / 204, 1040 pairs), 5
  `Myriad Pro+DFGGothicP-W5` (7840, 900 / 256 / 132, 1959 pairs), all with full ASCII. The Latin TTFs have 319 glyphs, 39-53
  KB, built in 2-4 ms; FreeType loads them (family, kerning flag, metrics) and draws "Equipment" in Biomass and "Damage Per
  Second" in Tigensu as the game does; FreeType applies the font's kerning (Myriad's AV -50 and space-T -38 of 1024 units,
  through `FT_Get_Kerning`). Parsing all 22,000 glyphs of the 7 MB file takes 100-150 ms (once, when the cache is built).
- Timing (Release, one thread): the tab 1.5-2 ms at 2x, #324 9 ms, the whole equipment screen about 30 ms at 1x.

**The rail in the game's art** (`plugin/RailArt`, 2026-11-04). The mod (`game/GameArt`) copies the movies' `RawData` to
`%LOCALAPPDATA%\MEVR\gameart\<Package.Movie>.gfx` 90 ticks into a level (packages not in memory loaded through
`DynamicLoadObject`; a file rewritten only when its size changes). The host reads three of them when the rail's document is made
and whenever they change (looked at every 2 s): the fonts (`FontAsTtf`, registered with RmlUi from memory as "ME1 Biomass",
"ME1 Tigensu", "ME1 Myriad"), `leftTab`'s primaryNormal, primaryMouseOn, selectedMouseOff and selectedMouseOn frames at 300 x 60
(insets left 50, right 15, `cornerScale` 60 / 41.1), and #324 at 360 x 620 with insets left 262 (the side bump and the whole
title notch, about 200 x 30, at the game's size: squeezed by a 60 px inset it held no title), top 60, right 60, bottom 50. All
of it in 158 ms, once (the fonts' 7 MB parse is most of it). The document's body gets `art` only when all three loaded; the RCSS
(`body.art ...`, `box-sizing: border-box` since the textures are exactly the boxes' sizes) puts the title in Biomass in the
notch, the entries in Tigensu on the tabs, no icons (the game's tabs have none). Offline look:
`mevr-menu-preview --gameart <folder>` (`rail-alone`, `-squad`, `-hover`, `-equipment.png`). [verify] in the game: the cache
written on a real level, the art picked up without a restart, legibility of 26 dp Tigensu at 0.42 m.

**Not drawn** (counted in `RenderNotes` for the log): bitmap fills (transparent), edit texts and static texts (DefineText;
none in these movies), buttons, imported characters (resolve them from the named movie's exports), filters (glow, drop
shadow, blur) and blend modes other than normal (drawn as normal; layer groups aren't composited as a group). Nested sprites
show their frame 0 unless `playNested`; ActionScript doesn't run, so states a script sets (text, `gotoAndStop` on children,
visibility) aren't applied. Stroke scaling flags and pixel hinting are ignored.

Tests (`tests/GfxTests.cpp`, synthetic movies only): parsing and labels; a hole stays empty and a half-covered edge pixel is
half; gradient end colours; the clip layer hides what it should and never paints; a colour transform; the nine-slice's corner
unscaled (and at `cornerScale` 2); a 2 px stroke; a morph at ratio 0.5; the import counted; the TTF's checksums and
directory; FreeType: family, metrics, advances, the kerning pair, an 'O' with ink on the ring and none in the hole; every
truncation of the movie and 400 random byte flips parse, render and convert without crashing.

## 6. Touch on the game's own screens (2026-11-05)

**Decision (the user, 2026-11-05), replacing a touch inventory of our own:** "The UX of the wrist mounted menu would remain, all
of the visual states would exist as well. The desired approach is that the holographic display would likely still use the
existing menu/sub-menu that's being rendered. The only change is that I would do a touch interaction. The idea is that this is
a wrist projected computer that I can interact with via touch." So: the wrist tap, the omni-tool, the rail and the game's own
screens projected from the display stay as they are, for all six entries; what's new is that the fingertip works them.

**The problem to solve is the targets' size, not the input.** Measured from the in-game snapshots: on a wrist screen 0.55 m
wide at 0.48 m, the equipment screen's buttons are 0.8 cm tall, its weapon-type icons and squad tabs 1.2-1.4 cm, its list rows
about 1.3 cm; fingertip targets want 2 cm and more. A screen big enough for that (rows 2.5 cm: about 1 m wide) would stand 0.9
m away at the 60-degree limit, out of reach. The equipment screen's handler is `BioSFHandler_PCInventory` (below): the PC layout,
made for a mouse, with mouse-over states, which the fingertip's hover drives before it presses. Prior art: Titanfall 2 VR is
closed (all rights reserved) and has no inventory; Overlord (MW2CR VR, GPL-3.0, research/03) shows the game's native menus on
cylinder layers with a laser (no fingertip, wrist or touch-scroll UI in its code at 11f3005). The design references stay
Half-Life: Alyx and Fallout 4 VR's Pip-Boy (research/53 section 6).

**The plan:** check in the game what the fingertip already does on each screen (a tap on a row, a tab, an icon, a button; a drag
on a list), then help where it misses: the hover's cursor held steady while the finger pushes in (the press lands where the
hover showed), and, if needed, the screen's own controller actions as large buttons on the rail (through `GuiKey`, as the
back-out's B goes).

**The first tap in the game (2026-11-05 00:08-00:20, fake headset, BIOA_UNC20, the equipment screen on the wrist after
`GiveAll`):** a replayed fingertip (`make_screen_touches.py`, a scratch generator: the wrist pose of `make-wrist-recording.py`, the
right index fingertip from 10 cm in front along the screen's normal to 1 cm through) pressed list row 3 (Breaker X) at (1365, 1418)
px of the 2344 x 2392 window, 5 mm from the aimed point; the game didn't select it. Why:
- **LE1's Flash screens read the Windows cursor's place, and only when real mouse input arrives.** The equipment movie's
  `_root._xmouse`/`_ymouse` (read with `mevr panel Inventory var`) stayed at (418.3, 265.5) stage units after a posted
  `WM_MOUSEMOVE`, after `SetCursorPos` alone (the game window in front) and after `BioPlayerInput.SmoothGuiMouse`'s result was
  replaced for 10 ticks (one X and one Y call per `PlayerInput`); a `SendInput` relative move moved it. Then (00:41) `SetCursorPos`
  followed by a one-count `SendInput` move and back put it exactly where the cursor was, three times out of three: **movie x =
  cursor x * Stage.width / client width, movie y = cursor y * the same - (Stage.height - 720) / 2** (the 720-tall content centred
  in a 1280 x 1306 stage; client 2344 x 2392: (1001, 800) -> (546.6, 143.8), (600, 1200) -> (327.6, 362.2), (1400, 300) ->
  (764.5, -129.3), each within 0.1 of the prediction).
- **The Windows cursor can't reach the window's lower part:** the game's window (2344 x 2392, the stereo target's aspect) is
  taller than the monitor (5120 x 1440), and the cursor stops at the monitor's edge, so the movie's mouse never went below 492.7
  (client y 1439). A first steering by relative moves (00:37, `SendInput` in a loop from the mod, the movie's mouse read back)
  reached a row (row 3's tap selected Breaker X: its middle sits just above that edge) but not the weapon-type tabs or the squad
  tabs (Ashley's at client y 1697, below it): both taps landed with the cursor held at the edge.
- **Clicks do arrive as posted messages:** a posted `WM_LBUTTONDOWN`/`UP` ran `BioSFHandler.SendMouseToScaleForm` on every handler
  on the stack (a call trace), at wherever that cursor was. So the pointer's clicks (ray or fingertip) have always gone to the
  game's own cursor, not to the pointer's point: research/42's "which of the two mouse paths": the cursor's place, read on real input only.
- **The left hand pointed at its own screen:** the projecting hand's fingertip touched the wrist screen (4 mm away in a replay; it
  scrolled the list twice) and its ray moved the game's cursor. The host now leaves the projecting hand's fingertip out on a wrist
  screen and the rail (`NoteGameUiQuad`'s `projectingHand`); its ray too (next deploy).
- **A tap clicks where the finger touched:** the touch's point is pinned from contact through the tap's button up (or a hold's
  button down), so sliding while pressing or pulling out aside doesn't move the click (`core/vr/GamePointer`, unit-tested).

**The fix (host, `plugin/GamePointer`, `[Pointer] gameCursor = 1`):** user32's `GetCursorPos` is hooked at attach; while the
pointer (a fingertip or a ray) is on one of the game's menus (flat or a world UI screen; not the galaxy map) it answers the
pointer's point (screen coordinates of the client pixel, not clamped to the monitor) for 150 ms after each frame on the screen,
and each move puts the Windows cursor there too and sends a one-count `SendInput` move and back (with the game's window in front;
else a warning), from the pointer's worker thread, before the click that follows. `mevr guimouse` (`game/GuiCursor`, a dev probe)
prints the movie's mouse and where the cursor the game sees would put it; the snapshot's `"gamePointer"."gameCursor"` counts the
answers and nudges.

**In the game (2026-11-05 00:48-01:12, fake headset, replayed fingertip taps on the equipment screen on the wrist):**
- **The cursor reaches everything:** the weapon-type tabs, the list rows and Ashley's tab below the monitor's edge light up under
  the fingertip (the game's own hover), and the movie's mouse sits on the pointer's point.
- **Clicks need real input:** with posted button messages a tab lit up and stayed lit, its click never came; with `SendInput`
  buttons the tabs, rows and squad tabs worked: the shotgun tab (slot 3 -> 2, the list of 73 shotguns), Ashley (member 0 -> 1, her
  Storm I), rows 2 and 3 selected. The steered clicks now always go by `SendInput`, from the pointer's worker after the cursor's
  placement, and are dropped (with a warning) when the game's window isn't in front: a click at the game's old cursor could
  press anything. Something on this machine takes the focus away during the runs (`explorer` came to the front twice).
- **But only some clicks land at once, and some a tap later.** With the game in front a tab tap's effect sometimes appeared only
  at the next tap; three taps traced with `mevr calltrace` all worked at once (`HandleInputEvent` -> `SendMouseToScaleForm` ->
  `SetItemFilterSlot`/`ChangeTargetCharacter` on the press), untraced ones mostly didn't. Waiting 40 ms after the last nudge
  before a button and a nudge after it didn't change that. The order of real input against the game's ticks is the suspect.
- **The deterministic route, and it works (01:19-01:33):** the game's screens take the mouse as GUI events
  (`SFXGameModeBase.GuiKey` -> `BioSFManager.HandleInputEvent` -> `SendMouseToScaleForm`; BIOGUI_EVENT 6 the mouse's motion, 50
  the left button, 52 its release, 28/29 the wheel). From the console (`mevr guikey`), with the Windows cursor on a tab and no
  real input: `SetCursorPos` alone left the movie's mouse where it was, `GuiKey(6)` put it exactly on the cursor (768.8, 344.7
  against 768.9, 344.8 predicted), and `GuiKey(50)` then `52` three ticks later switched the tab; five tabs in a row (pistol,
  sniper rifle, assault rifle, shotgun, pistol) each switched at once; four `GuiKey(29)` scrolled the pistol list four rows.
- **Built:** the host's pointer, while the mod takes them (HostServices v30 `takeGuiEvents`), gives the game's menus no real
  input at all: `GetCursorPos` answers the pointer's point and it queues the events (`core/vr/GuiEvents`: moves coalesced, a
  button never dropped); the mod sends them through `GuiKey` on the active mode each tick, a move before each button or wheel
  notch, at most one of those per tick (`game/GuiCursor`). An older mod that takes nothing gets the `SendInput` path. **In the
  game, replayed fingertip taps, the game's window never brought to the front:** the shotgun tab (slot 3 -> 2), Ashley's tab
  below the monitor's edge (member 0 -> 1, her Storm I), the pistol tab (slot 1, her Kessler I), list row 2 (Edge X selected
  and compared), the Equip button (Banshee X, then Breaker X equipped), and a 6 cm swipe up on the list (scrolled from Avenger
  X to HMWA X at the top): each at once, every time.
- **The wrist tap closed the screen** when a replayed hand reached for the Equip button: from the eyes the wrist sits in front
  of a wrist screen's lower part, and the fingertip passed 3.2 cm from the wrist point on its way (`tip_path.py` over the
  replay). The tap is now not taken while the fingertip is going for the wrist screen or the rail (`omni_rail::GoingForPanel`:
  within 15 cm in front of its face, inside it plus 2 cm; the wrist itself is 10 cm under the bottom edge, outside), and a
  fingertip that enters the tap zone meanwhile must leave and come back (unit-tested). The same reach then equipped the item.
- **Not covered by the fake headset:** a real finger's accuracy on 0.8-1.4 cm targets (the pinned tap and the game's own
  hover should help; the headset will tell), and the other five screens (Squad, Map, Journal, Codex, Computer) through the
  same path.

**The game's model, verified** (`mevr inv`, game/InventoryProbe, 2026-11-04 23:52 on the fake headset, BIOA_UNC20, after the
cheat manager's `GiveAll`): the equipment screen's handler (`BioSFHandler_PCInventory`) holds `m_oInvInterface`, a
`BioInventoryGuiInterface`: the layer between the game's items and its Flash screen. Read and called through our reflection
layer on the game thread:
- the target: `BioSFHandler_Inventory.m_nCurrentSquadMember` (0 Shepard); the slot: `m_eCurrentSlot` on both (3, the assault
  rifle); the slots in order: `lstEquipSlotOrder` = 3, 2, 1, 4, 15, 7, 5, 6 (assault rifle, shotgun, pistol, sniper rifle, ?,
  armour, grenades?, ?: names from `lstSlotDetails[].srSlotName` [verify]);
- `SelectItemSlot(slot)` then `BuildEquippableItemList()` fill `EquippableItemsList` (TArray<FItemInfo>): 77 assault rifles, 73
  shotguns, 73 pistols, 73 sniper rifles, 48 and 48 in slots 7 and 5, none in 15 and 6 (Shepard, after GiveAll);
- each `FItemInfo`: `ItemName` ("Tsunami IV"), `sophistication` (the level), `ItemCategoryName` and `ManufacturerName` (text
  references: "Assault Rifle", "Ariake Technologies" through `BioSPGame.GetSimpleString`), `m_price`, `InvIndex`, `m_bIsNew`,
  `m_bIsEquippable`, `m_rawStats.lstStats[3]` (type, 0..1 bar, absolute value: Lancer I damage 1 = 0.30 (120), heat 15 = 0.31
  (38), accuracy 3 = 0.23 (23)), `m_lstXMods`, icon numbers `nItemCategoryGuiIcon` and `nManufacturerIcon`;
- `GetEquippedItem(out FItemInfo)`: the item worn (Lancer I; HMWA X after GiveAll equipped it); `Equip(filteredIndex,
  bXferXMods)`, `Unequip`, `ConvertItemIntoResource(index, resource, sellAllJunked)` (omni-gel), `SortEquippableItems(mode)`,
  `BuildEquippableXModList(type)` exist with the parameters LExSDKv2 declares [verify each].
- The handler adds the squad (`ChangeTargetCharacter(n)`, `GetSquadMemberNames`), junk (`MarkItemAsJunk`), the mods-transfer
  question (`EquipItemProcessDoubleCheck`) and `EquipSelectedItem(index, xferXMods)`.

**The touch inventory of our own** (designed 2026-11-04, dropped 2026-11-05 for the decision above): an RmlUi document in the
rail's art in place of the movie, over this model through a new HostServices version. `mevr inv` stays as a dev probe.

**Still open from the Flash screens:** whether a wheel notch (the stick, or a drag) scrolls the game's own lists (the codex, the
journal): this save's lists were empty; the equipment list (filled after `GiveAll`) is the first to try.

## 7. The squad member behind the equipment and squad screens (2026-11-05)

The user asked for "the previews working for the player avatar for each squad member": the equipment (and XMods) screen's
squadmate and the character record's Shepard, which stood in a gap of the wrist screen since the world UI cleared `bFullScreen`
(research/53 section 1). Not section 4's hologram of our own: the game's own figure on its own stage, as the flat game shows it,
behind the game's own screen.

**Why it was missing: two things.** The game draws the figure in its UI world (`BioWorldInfo.m_UIWorld`, a `BioUIWorld`: a `UWorld`
of its own, `m_pWorld`, with its camera actor `m_pCameraActor`, the post-process chain `m_PostProcessChain`, spot lights, three
stands with a camera each and the pawns it spawns from the party), and only while a screen is full screen does the game
- **render it** (instead of the level), and
- **tick it** (`BioUIWorld`'s vtable slot 104, `0xB3B810`: if `m_bEnabled` and `m_bLoaded`, `0xB33EE0` drains the native command
  queue, then `UWorld::Tick(m_pWorld, LEVELTICK_All, dt)` with `GWorld` swapped). Every script native of the UI world (`SpawnPawn`
  `0xB3B500`, `TriggerEvent`, `UpdateAppearance`, `UpdateHeadGearVisibility`, `AttachOmnitool`...) only queues a command
  (`m_aCommandQueue` +0x140 under the critical section at +0x178); the spawn command (`0xB32880`) swaps `GWorld` to the UI world and
  spawns the pawn at the named stand. With the screen not full screen nothing drained the queue: `BioSFHandler_Inventory.
  Update3DCharacter` called `SpawnPawn` (call trace) but no pawn existed in `BIOG_UIWorld`, and the Kismet that moves
  `CameraActor_3` to the screen's stand never ran (the camera stayed at the last screen's stand, (-1336, -1680, 82), looking at
  nobody; the equipment's is (-1674, -45, 27)).

**How a scene capture picks its scene, and Umbra** (Ghidra on a copy of the project, 2026-11-05):
- The capture loop at the top of `0x76EE20` calls `0x742C80` per capture with the eye renderer; the 2D probe's `CaptureScene`
  (vtable slot 1, `0x4EE4B0`) reads its render target from the probe's `+0x1C` (`mov rcx, [rcx+0x1C]` at `0x4EE513`; the probe is
  packed on 4 bytes) and builds its view family on the eye renderer's **first field, the FScene** (`0x73B1C0(&family, target,
  *renderer, ...)`). So a capture renders whatever scene that field holds. `UWorld::Scene` is `+0x70` (`FViewportClient::Draw`
  reads `GWorld + 0x70`; found the same at run time).
- The renderer's `+0x5C` (its family's `+0x54`) is the Umbra flag: `InitViews` (`0x768090`) takes Umbra's path when it's set. On
  the game thread `BeginRenderingViewFamily` (`0x7655A0`) calls `0x7526C0` for each of the scene's captures while the eye family
  uses Umbra: the probe's slot 8 (`0x4FD550`) sets the capture's Umbra camera, kicks its query and counts it in the probe's `+0x6C`
  (on the render thread); `CaptureScene` then renders the capture through Umbra (consuming it) while that count is above 0, and
  without Umbra (`0x76BC00`) when it's 0.
- **Two failures on the way, each a hang of the game:** with only the scene swapped, Umbra's visible instances (the level's
  database) indexed the UI world's views out of range (render thread fault at `0x76A5FB` in `0x76A570`, called from Umbra's
  visible-instance callback `0x8BE0B0`); with the eye renderer's Umbra flag also cleared for the call, the capture's already-kicked
  Umbra query was never consumed and the eye's own resolve waited for ever (`0x8BFE64` in `UmbraResolveViews`, a kernel wait in
  Umbra's code; render thread stack from `mevr-stack-sampler`).

**Built** (`game/UiWorldFigure`, host `plugin/UiWorldFigure`, `[WorldUi] figure`, `figureOpacity`; `vr::world_ui::State` grew: host
and mod deploy together):
- While the equipment, XMods or squad screen is up in the world UI, the mod **ticks the UI world** with its own Tick (the object's
  vtable slot 104, checked to hold `0xB3B810`, the address table's `UBioUIWorld::Tick`), unless the UI world's clock moved without
  us (then the game ticks it and ours stands down).
- A scene capture of ours (`game/SceneCaptureRig`, in the level, 1280x720 A8R8G8B8, the UI world's `UIWorld_PostProcess` chain) is
  pointed each tick with `CameraActor_3`'s place, rotation and `FOVAngle` (30; 29 on the squad screen).
- The host hooks `0x7526C0` (`plugin/UiWorldFigure::Install`, the address table's `scene capture's Umbra camera thunk`) and skips it
  for the capture whose probe holds our render target, so no Umbra query is ever kicked for it; in the capture loop's hook
  (`plugin/RenderLevers`) the same capture gets the UI world's scene in the eye renderer's first field for its call (put back after),
  while its probe has no Umbra query pending (else it renders once as the level, consuming it). The UI world's scene must be another
  FScene (the same vtable) or the capture is skipped.
- The world UI panel's blit (`HalcyonOverlays`, `PSMain`) draws its picture under the game's UI over the 16:9 stage at
  `figureOpacity` (0: the backdrop's 0.8). The texture is found as the scope capture's is (`NoteDevice` first: it sits behind an
  unaligned pointer), A8R8G8B8 read as `R8G8B8A8_UNORM_SRGB`.

**In the game** (fake headset, BIOA_UNC20, the replayed wrist, 2026-11-05 07:48-07:51): the equipment screen on the wrist shows
Shepard in his armour holding the assault rifle where the flat game shows him (the same place against the title and the name tabs
as the game's own full-screen render of the same moment), on the UI world's blue backdrop; a fingertip tap on Ashley's tab put Ashley
there in her armour with her Lancer I; the squad screen shows Shepard's head and shoulders, the game's close framing, and turns his
head between snapshots (the UI world animates). Its Toggle Helmet tap runs the game's chain (`ToggleHelmet` ->
`SetHeadGearVisiblePreference` -> `BioUIWorld.UpdateHeadGearVisibility`, queued and drained by our tick), yet the helmet stayed on
both ways [verify: whether the game keeps helmets on there, against the flat screen]. Logs `ui world figure:`; snapshots `"figure"`
(host) and the world UI's `"figure"` (mod); `mevr uiworld` prints the UI world, its vtable, its queue, its camera and our capture.
Not covered: the XMods screen, a squad of three, the cost in a heavy level (the UI world is a small scene of its own, rendered once a
frame at 1280x720 while one of these screens is up).

## 8. Rail opening handoff and request provenance (2026-11-07)

The read-only investigation distinguished two faults. A rail click and a ray click share `HandlePick` and the same request
slot; contact/release timing can change whether a Present samples the opening gap, but there is no touch-only rendering path.
`GameMenuRequest` runs before `world_ui::Tick`: `Show*Gui` can enter mode 7 before the mod classifies/publishes the screen.
Halcyon's next decision can select its large menu quad, then PresentationHold can retain that decision for another 100 ms.
Separately, `gUsed` remembers a selection target, not a confirmed use. Direct rail Equipment lacks the browser wheel and can
therefore satisfy Inventory's remembered-use heuristic, attributing the opening to an unrelated `BioUseable`.

Implemented here:

- [GameMenuRequest](../src/game/GameMenuRequest.cpp) arms an eligible opening on the game thread immediately before
  `Show*Gui(true)` or `ShowMenuGui`, after function/parameter checks and the existing backout/settle sequence. Eligibility uses
  `[WorldUi] on`, the intended screen and known opening stack (Squad/Map's browser wheel), reflected panel access and the known
  gameplay view/cockpit. The visible-stack screens veto remains authoritative after the call. Failed calls, a rejected pause
  menu, replacement, loss of eligibility and unload cancel; missing publication times out at 500 ms, including during a game-thread hitch.
- [HostServices v34](../src/mod/ModApi.hpp) appends an origin-preserving request callback, a reserve/cancel callback and the
  heartbeat callback. The v19 callback still returns a bare action for older mods; the enlarged world-UI State remains size-gated.
  Host and mod must deploy together. A generation plus intended visible-screen bit acknowledges the opening synchronously with
  publication. Empty/emitter-only publications cannot acknowledge or erase the separate reservation. `State.active` is never faked.
- [Host WorldUi](../src/plugin/WorldUi.cpp) separates drawable ownership from bounded presentation permission. The small `[MEVR]`
  seams in [xr_session](../src/halcyon/le1/xr_session.cpp) admit pending mode-7 ownership and immediately accept the authorized
  plain-VR decision in [PresentationHold](../src/core/vr/PresentationHold.cpp). Pre-mode-change gameplay permission also prevents
  the old flat decision surviving a backout/opening. Pending ownership does not admit mode 9 or mode 10 or override the front end,
  movies, conversations or cinematics; the existing active mode-10 gate is unchanged.
- The opening guard skips eye-image copies and reuses the last clean world projection and released eye images until a classified
  panel has actually received redirected UI and been submitted. Pending UI is captured but is not drawn as the ordinary HUD panel.
  Cached declarations are invalidated when another presentation overwrites those images. The guard is also bounded to 500 ms.
  If no clean world image is available, it submits no world image during the guard rather than declaring an unrelated image as
  the world; the normal path resumes on acknowledgement or timeout. This fallback and the actual first fresh render remain [verify].
- [Origin::OmniRail](../src/core/vr/GameMenuRequest.hpp) travels atomically with the action through the slot, scheduler and backout
  switch (including Computer's shared PauseMenu action). [OpeningSource](../src/core/vr/WorldUi.cpp) retains it across related
  personal panels independently of the presentation timeout, and clears it when the GUI stretch ends, an unrelated screen takes
  over, the request is rejected/replaced, or the mod unloads. The game skips both `gUsedAtOpening` and `AnchorOf` for that opening,
  requesting Wrist/WristOnce according to `wristFollow`, including a rail pick in the Mako. Missing tracking still falls back to the
  room. Genuine use openings keep the existing anchor and cockpit policies; `kOmniRailOpen` is not used as provenance.

Logs: `world ui: reserved for Inventory (rail)` (or another intended tag), reservation released/cancelled/timeout. The existing
heartbeat now includes cumulative `reservation Presents`, `flat-panel frames during reservation` (expected **0**) and clean-eye
holds. The counter samples every submitted Present's actual flat-layer branch, including a reservation begun after its early
decision; it is not inferred from pointer appearance logs or serialized burst snapshots.

Offline validation: monolithic Release `MEVR-LE1` and `mevr-tests`, the test executable and SPDX check. Tests exercise expiry at
500 ms, empty/mismatched/stale publications, stale cancellation, replacement and unload; rail origin through the request slot and
settling; related-panel provenance and genuine-use reset; placement overriding remembered anchors; and immediate authorized
PresentationHold acceptance with the ordinary hold retained for later transitions. MSBuild needs explicit installed SDK discovery
properties in this sandbox, and the SPDX script uses an accessible Python interpreter because the configured user Python is denied.
No game launch, deployment or headset validation in this run. The [headset checklist](../notes/headset-checklist.md) retains touch/ray
comparisons, useable-facing Equipment -> XMods, Computer -> Options/Save/Load, excluded screens, rejection/timeout, and the unaffected
presentation modes. A recorded **zero** counter plus eyes/layer inspection is still required to establish the runtime result.

## 9. Reachable rail and a light powering up (2026-11-08)

The player in the headset could not reach the rail on the screen's left without touching the screen on the way. They asked
for the rail on the right, sliding into view, and for the omni-tool to turn on from dim light rather than appear at full brightness.

`OmniRail::Beside` now takes a side (+1 right, -1 left); `[OmniTool] railSide = right | left` defaults to right, read with the
host's existing profile reader. The rail stays in the screen's plane at `kGapM`, as tall as its settled frame. A pure `Slide`
interpolates position, normalized shortest-path quaternion and size over 0.28 s with cubic ease out; opacity goes from 0.3 to 1.
It starts at the rail's last standalone pose, otherwise tucked under the chosen edge, 5 mm behind the face. Its starting pose
is stored relative to the destination so moving the wrist carries the slide. The screen exposes its frame before unfolding:
another tab's 0.18 s unfold must not collapse/restart the rail. Rail-request backout gaps hold the pose (bounded to 2 s); a
screen closing without a pending rail switch closes the rail. The existing mode gate and `closed by itself` log remain before
the Shown decision. Placement uses the published panel/display, never a raw camera height; the floor-locked hold is unchanged.

Drawing, the rail pointer and wrist-tap suppression all receive that frame's interpolated quad. The rail steps before the game
pointer (its layer still submits in its original order); while it claims the right hand, the game pointer releases rather than
click the screen behind it. The left projecting hand remains excluded. One `omni-tool rail: slides to the screen's right
(... m in 0.28 s)` line per slide; snapshots `omniRail.rail` add `side`, `sliding`, `slideS`, `opacity`.
OpenXR composites by layer order rather than quad depth: the tucked start therefore clips its canvas/quad to the part outside
the selected screen edge. The pointer uses that same exposed quad and maps its cropped pixels back onto the full rail canvas;
the hidden part cannot intercept a touch/ray. A slide from the standalone rail stays fully visible throughout.

`core/vr/OmniPower.hpp` provides deterministic linear luminance: 15% to full over 0.60 s, quadratic ease in, two small strikes
dying away in the first 0.15 s. The game-thread start clock travels in the size-gated world-UI State, also on inactive
emitter-only publications (and console/power-wheel requests without a screen). Host and mod must deploy together. The fan's
premultiplied pixels are regenerated during the rise in steps of 0.05 (about 17 pictures), each into one swapchain image (filling
all three each frame would wait on images the compositor still holds), then cached; the rail multiplies its slide opacity by the
same light curve.
The screen's own unfold and existing `kFadeS` close path stay intact.

**Engine path, still [verify] at run time:** the local SDK declarations expose `BioVisualEffect.SetScalarParameter(sParameter,
fValue)` and its `m_CachedInstanceParameters` (name, current value, initialized bit, resolved property targets). We use that
effect-wide setter only for explicit brightness/intensity names with a positive finite baseline and initialized nonempty
targets; it preserves the original baseline at full power. This can reach material and particle properties through the game's
own bindings and avoids guessing a particle parameter or modifying shared prefab/material assets. Missing reflection or
bindings logs `omni tool: power-up through nothing found: full at once` and the cached names. A failed call restores full values
and logs the fallback. New reflection paths/parameters have ReflectCheck rows. There are no new direct writes to engine memory;
all brightness changes call through `ue3::Params` / `runtime::Call` on the game thread. The headers establish the API, **not that
this prefab supplies a matching binding, nor that it dims both pieces and particles**. That needs the game; fallback is not
proof of a successful gauntlet ramp.

`mevr omnitool on` now restarts the effect and logs curve samples at 0, .03, .06, .10, .15, .30 and .60 s with the selected
engine path. `mevr omnitool state` reports `powerPath`, `onMs`, `luminance`, `powerDone`; `mevr omnitool off` closes as before.
Use `mevr omni equipment`, then the other rail entries, to inspect the slide log and snapshot, and repeat with a wrist tap
and right fingertip/ray during the slide. Compare `railSide = left`, switching tabs, B/Close, and reopening through the game's
own menus. In the headset judge reach without screen contact, timing/legibility, natural wrist motion, subtle flicker, both
gauntlet pieces and particles, fan/rail synchronization, the power wheel, and seated/standing floor continuity.

Offline checks: `OmniRailMotionTests` covers mirrored/rotated placement, tuck, easing/endpoints, quaternion normalization and
shortest path, moving wrist, lifecycle, hit geometry, curve bounds/determinism/steady rise, beam dimming and the inactive clock.
`mevr-menu-preview` also writes `rail-placement.svg`, a face-on geometry/curve diagnostic using the core functions, alongside
the existing `rail-*.png` canvases. Monolithic Release `MEVR-LE1`, `mevr-tests` and `mevr-menu-preview` built successfully with
the project's warning-as-error flags. `build-mono/Release/mevr-tests.exe` ended with `all tests passed`; its TEMP/TMP and
LOCALAPPDATA were redirected inside this worktree, so the optional native dump check used synthetic images only. The WARP
preview exited 0 and produced all five rail PNGs plus the valid placement SVG; the touch canvas was visually inspected
(fallback art, no game-art cache supplied). SPDX passed; OKF passed (27 files); `git diff --check` passed. No game launch,
deployment, commit or changes outside this worktree.

2026-11-08 combined test handoff: the committed rail/power-up change is now included in the
installed menu/VDXR/blur-guard candidate described in [research/62](62-motion-blur-and-menu-pacing.md).
The combined LE1 build and selected tests pass; installation and matching runtime assets are verified.
The new menu-return reset policy is conditional on the native blur guard's health. The earlier
physical blur test used the old rail; combined rail/power-up headset acceptance is still pending.
### 2026-11-09: headset report, edge reveal and drawn-finger touch

This supersedes the 2026-11-08 motion and cache-only brightness attempt above (commit 6d38cbc). The player's report:
"it's now pretty stuttery when it opens up to the right", asking for "almost a slide to the right animation when the menu
screen is drawn"; while open, "ensure it still matches our fingertip location", because "it looked like it was mapped to
our controller again".

The supplied LE1MEVR.log observations (2026-11-09 10:03-10:10; not re-read from the game folder here) showed 0.237, 0.478 and
0.628 m moves in 0.28 s while heartbeats held 86-90 fps: the long standalone-to-beside traverse and cubic ease-out's fast
start read as a jump. One first visible tucked sliver was only 0.02 x 0.39 m. Every opening logged the tap on controllers
("not on foot"): FillBody admitted only mode 0 even though wrist-screen arm IK draws first-person arms in modes 7/10 using
the held on-foot view. Screens and the puzzle pad separately used only controller aim-offset fingertips. The gauntlet logged
"none or reflection unavailable" cached parameters and stayed full brightness: no established power-up target.

Changes in this worktree:

- The screen unfolds first for world_ui::kUnfoldS (0.18 s). Every new rail reveal then travels only Tucked -> Beside at the
  selected edge, for 0.43 s, cubic smoothstep ease-in-out (3t^2-2t^3). Peak speed is 1.5d/T:
  about 0.83 m/s for 0.237 m. A standalone rail fades at its existing location for 0.10 s during the unfold; the edge reveal
  uses constant opacity and Exposed's crop. Wrist motion carries the relative slide. Tab changes/backout gaps retain it.
  Timing uses uncapped performance-counter deltas; a delayed frame advances by actual elapsed time. The screen publishes
  its unfold age inside the host so a late first rail frame waits only the remaining unfold. No engine/shared struct changes.
- Pose and imageRect crop alone reveal the rail: no document rerender each slide frame. Standalone luminance/fade changes
  are quantized to eighths. Hover/press/document changes can still render normally. Drawing, touch, ray and wrist-tap
  suppression use the same exposed quad. Completion logs once: `omni-tool rail: slid out of the screen's right edge
  (0.237 m in 0.43 s, 39 frames; elapsed ... s)` (frame count depends on actual Presents). Compare frames and elapsed against
  heartbeats to distinguish dropped frames from perceived motion. `railSide = left` mirrors it.
- FillBody now admits GUI modes 7/10 only with a wrist screen, active view_anchor hold and gHold.footFrame. Its conversion
  uses that saved on-foot frame, never the live GUI camera. First-person arm IK and posed bones are still required. The
  existing size-checked hud_pieces::Pieces transports the four bones unchanged; HalcyonOverlays passes Body into the rail,
  game_pointer::Frame and omni_pad::Frame. All three take BodyFingertip for right-hand touch, retaining controller offsets
  as fallback, and log the source when it changes. The projecting left hand neither touches nor points. Existing mouse,
  puzzle input isolation, press/release and haptics remain in place. Pieces and State sizes did not change; build/deploy host
  and mod together as usual (this task performs no deployment).
- The first wake per session and `mevr omnitool params` log a read-only discovery: adopted component/template, each emitter,
  LOD0 modules (including required/spawn/type data), actual reflected raw-distribution references (including RwVector and
  array wrappers), particle-parameter class/ParameterName/default/modes, existing component InstanceParameters with types
  and values, required/module and mesh-particle/crust materials (including live PSC SMComponents/SMMaterialInterfaces overrides), MIC scalar/vector names/values and parents. Non-parameter
  distributions are also identified, so a hardcoded color is distinguishable from an available input. Empty caches say
  `0 entries`; unresolved/unreadable ones say `reflection/read unavailable`. Shared materials are never edited.
- The runtime route keeps initialized effect-cache brightness bindings if available. Otherwise it tries a direct-mode
  brightness/intensity scalar or a color-module vector parameter on the adopted PSC, via SetFloatParameter,
  SetVectorParameter or SetColorParameter. Baselines come from existing InstanceParameters, otherwise the distribution's
  authored constant; color alpha is preserved. Non-direct mappings, incompatible types, nonfinite/zero baselines and
  unrelated spawn/lifetime inputs are rejected. If no particle input is usable, an already effect-owned MIC brightness
  scalar may use SetScalarParameterValue; ownership requires an Outer chain to this effect or an adopted component.
  Missing inputs log `nothing found: full at once` with the cache status and full discovery above. Call failure attempts
  baseline restoration and logs the failing route. Calls run through runtime::Call on the game thread; no new direct
  writes to engine memory. ReflectCheck includes the new classes/fields/functions/parameters and a dynamic field inventory
  for the distribution walker. A successful call still does not prove visual coverage: next session must show the bindings
  and both gauntlet/display pieces must be judged in the headset.

Offline validation (2026-11-09): configured `build-mono` with Visual Studio 17 2022, x64, MEVR_HOT_RELOAD=OFF.
Release MEVR-LE1, mevr-tests and mevr-menu-preview all built successfully under the project's /W4 /WX policy. The test run
ended `all tests passed`; motion tests include 30/90/144 Hz timing, a delayed frame spanning both phases, a late first screen
frame, a stationary standalone fade, the hidden start and exposed touch/ray geometry, symmetric easing and peak speed below
1 m/s. TEMP/TMP and LOCALAPPDATA were redirected to build-mono/qa-temp and qa-local within this worktree, so the optional
native .text dump check used synthetic images only. WARP preview exited 0 and wrote the rail/pad PNGs and rail-placement.svg;
the SVG parsed as XML and rail-touch.png was visually inspected (fallback art, diagnostic only; no game-art cache supplied).
SPDX: `every source file has an SPDX identifier`. OKF: `27 files, every concept typed, indexes complete, links resolve`.
`git diff --check` passed. The development-only ReflectCheck.cpp (excluded from the no-SDK monolithic build) also passed an
MSVC syntax-only /W4 /WX check with the project's SDK header/compile conventions. These are offline checks, not runtime
reflection agreement or gauntlet coverage acceptance. No game launch, deploy, push, branch change, history rewrite or commit.
The player's log is the runtime evidence; the new behavior remains headset QA.

## 10. The wrist tap on ME3 (lane OMN1, 2026-11-26)

**The owner's report (ME3, headset):** tapping the wrist showed the target but never opened the rail; the controller's menu
button opened the game's menu, and over it "a slide over menu" (the rail sliding out beside a flat copy of the menu).

### What the logs showed

- The owner's `LE3MEVR.log` (13:35 and 13:49 sessions): `hud pieces: not on ME3 yet ...`, `omni-tool rail: touch from the
  controller (no body)`, and every near reach `closest 4.6 cm` / `4.7 cm (a tap counts within 4.0 cm): no tap`. ME3's mod never
  published `hud_pieces::Pieces` (the LE3 host didn't serve `setHudPieces`, `game/HudPieces` stood down by name), so the target
  was `omni_rail::TargetPoint` at the controller's wrist point and the tip the controller's aim pose + 3.5 cm. The player aims
  Shepard's drawn fingertip at the drawn arm; the two controllers' points then stop centimetres apart (the controllers touch).
  ME1 and ME2 use the drawn arm (section 3) since 2026-11-05.
- Halcyon's `ME3PassiveDxgiProbe.log`: every wrist screen in the owner's sessions (2026-11-19, 11-26) is
  `[PRESENTATION] submit=CINEMATIC_MONO`; the fake headset's runs (11-17, 11-23) were `GAMEPLAY_STEREO`. me2_xr.cpp calls a frame
  cinematic when the game camera's raw half-FOV is under 32 degrees, vetoed only in game modes 0..4; ME3's GUI mode is 9. The
  owner's render size (0.85 of the eye, 2288x2448, near-square) gives the camera a 55.3-degree FOV (the mod's heartbeat `FOV 55.3`;
  70.0 at the runner's default 3072x2216), so the GUI mode read as a cinematic and the flat panel showed the frame behind the wrist
  screen and rail.
- The rail beside a screen the game's own key opened is ME1's and ME2's design (section 2: it "also shows by itself beside any of
  its screens the game's own keys or wheel opened"); checked on ME2 (Save 36, `mevr omni computer`: `shown beside the screen ...
  slid out of the screen's right edge`). Only the flat frame behind it was wrong.

### What changed (the steps, file by file)

1. `src/game/HudPieces.cpp`: the LE3 early return is gone; ME3 runs the shared `Tick` (the gun's state from the aim ray, the arms
   in `FillBody`: `LeftWrist`, `LeftElbow`, `RightIndexFinger1`, `RightIndexFinger2`, the same names on ME3's skeleton, bones 23,
   22, 54, 55 on `HMM_ARM_CTHk_MDL`) and publishes it. ME3's own log lines say that no panel goes on the gun (`hud pieces: a pistol
   is out: the omni-tool's wrist tap waits until it's holstered`); one line at start says the pieces stay on the HUD panel.
   ME1's and ME2's object code is identical (`dumpbin /disasm` and `.rdata` of the LE1 and LE2 objects of `game/HudPieces.cpp` and
   `plugin/ModLoader.cpp`, main against this lane: only the debug section's size differs).
2. `src/plugin/ModLoader.cpp` `WithHudPieces`: serves `setHudPieces` on the LE3 host too (`kForTheWristTap`, a constexpr false
   elsewhere). `caps.hudPieces` stays false on LE3, so `SequelOverlays` cuts and draws no piece; `MenusLe2` reads the arms into
   `omni_rail::Frame::body` and `game_pointer::Frame::body`, and `pieces.gunVisible` into `rail.gunDrawn`, as on ME2.
3. `src/halcyon/le3/me2_xr.cpp` (`[MEVR]`, after the `ConversationWorldOrComing` line): `if (MevrSeams::WorldUiOwnsGui(gm)) cine
   = false;`, the rule d3d_capture.cpp's menu presentation already follows.
4. `tools/make-wrist-recording.py`: `--menu T,T` (the left menu button, the game's Start, with replay `-Inputs`) and `--fov
   L,R,U,D` (each eye's field, for replay `-Fovs`).

### In the game (fake headset)

Sessions `%LOCALAPPDATA%\MEVR\sessions\20261126-141600-041-LE3-omn1-me3`, `...-LE3-omn1-me3-owner-size`, `...-LE2-omn1-me2`;
every restore `verification: 0 differences`, ME3's ASI folder and inis equal to a SHA-256 list taken before the first run.
- ME3, Save 31: `hud pieces: the omni-tool tap's bones: LeftWrist 23, LeftElbow 22, RightIndexFinger1 54, RightIndexFinger2 55`,
  `omni-tool rail: the tap's target is on Shepard's drawn forearm, the fingertip his`, `touch from Shepard's drawn fingertip`.
  A `--probe` snapshot, then `--body` taps (`make-wrist-recording.py tap.mevrrec 40 6,24 0 wrist "" "" 0.06 --body probe.json`):
  `the wrist tapped: open` (closest 3.7 cm), `closed` (3.8 cm), `open` again. The drawn target sat 7.6 cm from where the
  controller's target would have been.
- ME3 at the owner's size (`prep.ps1 -PreviewRenderSize 2288x2448 -Diagnostics`): the heartbeat's `FOV 55.3`; the menu button
  replayed (`--menu 6`, the owner's Quest FOV `--fov -54,40,44,-55`, `-Inputs -Fovs`) opened the Mission Computer on the wrist:
  `[CINETRACE] gm=9 ... cine=1 ... fov=55.3` and `CINEMATIC_MONO` for 34 ms, until the world UI owned the screen, then `cine=0`,
  `SOURCE_WAIT`, `GAMEPLAY_STEREO` (78 ms later), held while the screen stood (snapshot `2026-11-26_14-28-16-419`: the Normandy in
  stereo, the Mission Computer on the wrist, the target on the drawn forearm). Before the change the owner's logs stay
  `CINEMATIC_MONO` for the screen's whole life.
- ME2, Save 36 (the Normandy; Save 4 is a fight with the pistol drawn, `TryHolster` refused there, and the tap correctly refused
  `a weapon is drawn`): the same taps opened and closed the rail on the drawn arm.

### Not done, [verify]

- The tap in a real hand (the replay's arm hangs from level controllers: its drawn fingertip lies 19-21 cm from the controller's
  point, so the taps are aimed from a probe snapshot). A drawn-fingertip press on the rail's entries wasn't reached by script (the
  rail rides the drawn display, which the synthetic arm moves); the entries open ME3's pages (`mevr omni journal`, `close`).
- The first 34 ms of a screen the game opens itself (Start) are still flat: no reservation precedes it (the rail's requests reserve
  the GUI mode, section 8). `game pointer: the flat screen is up` stays noted from that frame until the GUI mode ends.
- ME3 stops animating every skeletal mesh while its window has no focus (`arm IK writeback: 0 UpdateSkelPose calls`): a replay run
  must keep the game in front (ME1's `game/FocusPause` is LE1-only). In a headset session the game normally has focus.
- On ME3 the engine's own `GetBoneLocation` of `RightIndexFinger2` differed 4.6 cm from SpaceBases in one snapshot (ME2: 0.01 mm);
  the tap reads SpaceBases. Not investigated.

## 11. The figure and the armour locker on the sequels (lane BETA12, 2026-11-28; T39, ledger G23)

**What the sequels show today.** ME3: the squad record (`SquadRecord`, 3D Shepard), the weapon bench and loadout
(`WeaponSelect`) and the armour locker (`Personalization`) set `SFXGUIMovie.m_bRequiresUIWorld`, and `game/WorldUi` leaves every
screen whose squad member stands in the UI world on Halcyon's native flat panel (`ShowsFigure`, "it shows the game's UI world":
the game then renders the UI world instead of the level and Halcyon shows its whole frame flat). Seen on ME3 (session
`20261128-120702-088-LE3-beta12-me3`, Save 31 at the CIC, a 2064x2208 preview frame): `mevr omni squad` put the Mission Computer on
the wrist, its Squad entry opened the squad record on the native panel (snapshot `2026-11-28_12-09-45-400`, tag
`b12-t39-me3-squad`: the UI world's Shepard and the powers list filling the view, cut at the edges, no room around it). ME2:
`Personalization` the same (research/le2-menus.md "The sequels' own screens"), its squad selection and weapon lockers not
figure screens of ours. Not seen on ME2 in this lane (no Normandy save in the fixtures or the runner's slots).

**The armour locker by script.** `mevr guimouse locker` (ME3, tests: `SFXGUIInteraction.ShowPersonalizationGUI` for the
player's controller, the function the locker's use calls; a ReflectCheck row) was called at the CIC and opened nothing: no focused
movie after 6 s. Halcyon's engine probe notes the Personalization movie's info loads with the cabin's area, not with the locker;
the CIC hasn't it. Reaching it needs Shepard's cabin (the Normandy's elevator to deck 1: a level stream), not done here.

**Why ME1's treatment doesn't port as code.** ME1's figure (section 7) is a scene capture of ours pointed through the UI world's
camera, given the UI world's FScene for its call, rendered without Umbra, and the UI world ticked by us while the screen isn't
full screen. Every one of those is an LE1 native seam: the UI world's Tick (`UBioUIWorld::Tick`, vtable slot 104, `0xB3B810`), the
per-capture Umbra camera thunk (`0x7526C0`, hooked by `plugin/UiWorldFigure::Install`), `BeginRenderingViewFamily` (`0x7655A0`),
the 2D probe's slot 8 (`0x4FD550`) and the capture loop's scene field swap (`plugin/RenderLevers`, `0x76EE20`/`0x742C80`). The
sequels have the shared parts (`game/SceneCaptureRig` runs on both for the galaxy map, `vr::world_ui::State`'s figure fields, the
host's world UI panel), but none of the five native seams is found in `MassEffect2.exe` or `MassEffect3.exe`, and two of them are
render-thread hooks whose mistakes hang the game (section 7's two hangs). That is a native lane of its own (the skill
`native-code`: Ghidra on each exe, patterns, `engine/Addresses.hpp` rows, the hooks in the sequel hosts), not a port.

**A cheaper route for the sequels, not built** (for the next lane to judge): leave the movie's UI world on (the game renders the
UI world as its main view, with its own camera, ticks and lights, as the flat game does), hold the eyes on the last clean level
frame for the screen's life (ME3's renderer already keeps the last clean eyes through a reserved opening:
`MevrSeams::WorldUiHoldFrame`), and draw the rendered UI-world frame under the game's UI on our room screen as ME1 draws its
capture (`plugin/UiWorldFigure::Picture`'s place on the world UI panel). Its steps: (1) a renderer seam that keeps rendering the
game's scene while the eyes are held and exposes that frame's left-eye image as a texture; (2) `game/WorldUi` keeps
`m_bRequiresUIWorld` for `ShowsFigure` screens instead of sending them to the native panel; (3) the host's world UI panel takes
that texture as its figure picture; (4) check that the UI world's render follows the head (Halcyon renders it per eye from the
UI world's camera) and whether that reads as a picture or swims. Checks: the squad record and the locker in the room with the
figure behind the UI, the level held around them, B back; ME1 unchanged.

## 12. The figure on the sequels: the game's own render (lane BETA14, 2026-11-28; T39, ledger G23)

Section 11's route, built and seen on ME3 and ME2. No LE1 seam is ported and no capture is made; the figure screen's UI-world
flag is simply no longer cleared, and the only engine write of its own is ME2's `bFullScreen` given back to a page cleared while
it was hidden (`FieldRef::WriteBool`, which journals it). The screen keeps asking for its UI
world, so the game renders that world as its frame, from its own camera, exactly as the flat game does; the renderer shows that
frame as the picture behind the screen's UI on our panel instead of on its flat panel, and keeps the eyes on the last clean pair.

**What ME3 showed before** (session `20261128-140853-468-LE3-beta14-me3`, Save 31 in the War Room, main 5158b122's code):
`mevr omni squad` -> the squad record on Halcyon's native panel (snapshot `2026-11-28_14-11-23-143`): the frame filled the flat
quad, Shepard and the powers list, the world gone. The renderer entered `MENU_MONO enter: input owner (gm 9 ...)` 28 ms after the
mod's `MenuBrowser down (it shows the game's UI world ...)`. At the N7 fixture (`open BioP_SPDish`, research/le3-combat-fixtures.md):
the squad selection (`PartySelect (focus) (UI world)`) stood in the room already, its eight squadmates drawn into the movie
itself (render-to-texture: they stay with the UI world turned off, `14-12-36-986`); the mission's weapon loadout (`WeaponSelect
(focus) (UI world)`) stayed on the native panel (`14-12-59-179`). ME3's movies fill their window at the 3072 x 2216 render size
(`mevr guimouse`: a 1280 x 923 stage).

**The route, in four steps (the code):**
1. **The mod keeps the UI world** (`game/WorldUi.cpp` `KeepsUiWorld(settings, screen)`: `[WorldUi] figure` on and
   `vr::world_ui::ShowsFigure(screen)`; false on LE1). For such a screen ME3's `SetRequiresUIWorld(false)` and ME2's
   `bFullScreen = false` are skipped, and `ui_world_figure::Tick(settings, screen, gameRendersUiWorld, state)` sets
   `State::figure = kFigureGameRender` (2; ME1's capture is `kFigureCapture`, 1) when the base screen still asks for it (ME3:
   `OpenPanel::uiWorld`, the movie's `m_bRequiresUIWorld`; ME2: the panel's `bFullScreen`). With `figure = 0` the screen stands
   like any other, its UI world cleared, the level behind and no squad member (ME1's `figure = 0`). `Personalization` (both
   sequels' armour locker, `SFXSFHandler_PCPersonalization`) is ME1's `Inventory` now (`core/vr/WorldUi.cpp` `FromTag`, sequels
   only), so it stands by the locker it was used at, as ME1's locker equipment does. Such a screen needs no view on foot
   (`CanPlaceWithView(screen, haveFootView, gameRendersFigure)`): a mission's loadout opens before any.
2. **The renderer** asks the new common seam `MevrSeams::WorldUiFigure(mode)` (host: `plugin/MenusLe2.cpp`, through
   `ui_world_figure::GameRenderWanted`: the GUI mode and a fresh active state with `figure == 2`). ME3 (`d3d_capture.cpp`
   `UpdatePresentationState`): such a frame's demand is `InputOwner`, i.e. its flat menu render (`MENU_MONO`: `CalcViewDetour`'s
   flat branch builds one view from the game's own camera, no head look, no stereo offsets; `DrawDetour` draws once), and
   `GetMevrFigure()` says why. `EmitUiDraw` sends that frame's UI draws to `MevrSeams::HudPanelDraw` (they went into the
   backbuffer in `MENU_MONO`). `me2_xr.cpp`'s submit takes a new first branch: no flat quad; the last released eye images with
   their own tags (`g_publishedEyes.TaggedPair()`, as `WorldUiHoldFrame`'s hold) as the projection layer, and the backbuffer
   (the UI world without the screen's UI) to `MevrSeams::WorldUiFigureFrame`. For 45 presents after a figure frame the same held
   pair is submitted while SFR waits for a fresh pass-0 capture (`SOURCE_WAIT`), instead of one flat frame. ME2: `GetMenuMode()`
   answers true for the figure (an atomic set once a frame in `me2_xr.cpp` from the seam, so the draw hooks and the game
   thread read it safely), its three draw hooks send the UI draws to the panel through `MevrFigureUiDraw`, and its flat branch
   is preceded by the same held-pair branch.
3. **The host** (`plugin/UiWorldFigureSequel.cpp`, the sequels' adapter of `plugin/UiWorldFigure.hpp`; LE1's adapter stays
   `plugin/UiWorldFigure.cpp`) copies the frame (`CopyResource` into an `R8G8B8A8_TYPELESS` texture read through an
   `UNORM_SRGB` view, decode 1; a float frame as it is) and `ForFrame` returns it from the second frame of a figure stretch (the
   first was drawn under the previous presentation) with `Picture::wholeWindow`. `plugin/SequelOverlays.cpp` passes it to the
   HUD panel's blit (`hud_panel::Frame::figure*`, then `BlitOptions`): under the UI over the whole window, at
   `figureOpacity` (0: the backdrop's 0.8), exactly LE1's shader path. While it is up the controllers touch and tap
   (`MenusLe2::Layers` drops the HUD pieces' body): Shepard's drawn arms aren't drawn or updated while the game renders the UI
   world, and a press aimed with his stale fingertip, 0.88 m from the controller's, missed.
4. **The picture doesn't swim.** It is the game's flat render, so nothing in it follows the head. Measured on the squad record:
   the figure's part of the panel image (u 0.2..0.48, v 0.15..0.95 of the shown crop) at the head straight ahead against 25
   degrees right and 10 down: mean difference 1.45 of 255, 3.4% of pixels over 8 levels; two snapshots at the same pose 12 s
   apart: 1.61, 5.5% (Shepard's idle animation). The held level is a world-locked projection at the pose it was rendered from.

**In the game** (ME3, the same session after the build; Save 31 and BioP_SPDish):
- `mevr omni squad` without tracked controllers: `world ui: a screen of ours shows the game's UI world ...` 22 ms after
  `CharacterRecord up`, `[PRESENTATION] MENU_MONO enter` and `[MEVR-FIGURE] ... the last clean eyes held` in the same frame,
  `ui world figure: the game's frame is copied ... 3072x2216 format 28, read as format 29`. The squad record stands in the room,
  1.20 x 0.68 m, 0.95 m ahead, Shepard behind its UI as the flat game frames him (`14-22-05-519`); after the snapshot fix below,
  the War Room's door and corridor held around it, seen through the screen's dark parts at ME1's 0.8 (`14-31-20-245`).
- A replayed ray and trigger on Pull (`make-galaxy-pick-recording.py --snapshot ... --panel-uv 0.70 0.29 --layer hud`): `the
  trigger clicked the game's menu at (2150, 745) px`, `SquadRecord.SendMouseEvent(31)`, Pull selected (`14-23-14-687`).
- On the wrist (`make-wrist-recording.py ... none 0 wrist`, then `mevr omni squad`): the screen 0.70 x 0.39 m projected from the
  wrist with the fan of light and the rail's Close beside it, Shepard behind the UI (`14-24-17-392`); a fingertip press
  (`make-rail-press-recording.py ... "5:0.68:0.424"` on the screen's quad from that snapshot): `the right fingertip pressed at
  (2096, 976) px`, Nova selected (`14-32-50-399`), the held level (the floor and Shepard's raised forearm) around it.
- B (replayed, `-Inputs`): back to the Mission Computer, `no screen of ours shows the game's UI world now`, `GAMEPLAY_STEREO`,
  one `SOURCE_WAIT` present held, the Mission Computer in the room with the level live behind it (`14-23-36-963`); B again:
  game mode 0, on foot (`14-33-21-007`).
- The mission's weapon loadout (`open BioP_SPDish`, `mevr omni party`): `Inventory uses the destination's current camera (no
  saved view in this world; no render hold)`, `Inventory up`, the figure route; the loadout stands in the room with Shepard's
  armour behind its slots (`14-28-15-434`; on the native panel before, the same frame read black: the panel's own colour path).
- No `off the game thread`, fault or stall lines; the stretch restored with `verification: 0 differences`.
- **The snapshot shows held eyes now.** The test loop copies each layer's image at its release; a held pair is never released,
  so the world layer came out black (`14-22-05-519-left-world.png`). On the last armed frame a layer not released meanwhile now
  copies its swapchain's last released image (`test loop: the left layer's image wasn't released while armed (held)`); every
  game, the test tool only.

**ME2** (session `20261128-143422-059-LE2-beta14-me2`, the owner's `Save_0036` on the Normandy, loaded read-only): ME2's Mission
Computer squad page is `CharacterRecord` (ME1's squad screen) and its Shepard stands in the UI world, so it is a figure screen
now (it stood on the wrist or in the room without him since lane D). The first build kept every figure panel full screen, and
ME2 opens the page's panel full screen and **hidden** behind the Mission Computer 170 ms before it takes the focus: the game
rendered its UI world into the eyes meanwhile and the figure then held that frame (`14-36-20-463`: Shepard's face filled the
held eyes). Fixed: only the screen shown keeps its UI world; a panel cleared while hidden gets `bFullScreen` back when it is
shown (`world ui: the CharacterRecord screen is shown: full screen again ...`), and ME2's renderer holds the eyes after a figure
stretch until SFR captures a new pass 0 (its stale-capture rule would put the last flat frame, the UI world, in both eyes).
After: `mevr omni squad` -> the squad page in the room with Shepard behind it and the Normandy's crew deck held around it
(`14-40-36-759`); B back to the Mission Computer with the deck live (`14-41-01-090`). ME2's renderer: `[VRSTATE] gm 7 live alive
-> FLAT menu panel` while it stands (its flat render), `[MEVR-FIGURE]`, then `-> VR`. ME2's squad selection (`open
BioP_N7Mine` from the same save): `PartySelect (full screen)`, cleared as before, in the room over the mine's tunnel with all
twelve squadmates standing in it (`14-42-00-156`): like ME3's, its figures are drawn into the movie itself, so it was never a
figure screen and is unchanged.

**What differs from ME1, and why:**
- ME1's level stays live around the screen (its capture renders the UI world beside the level); the sequels' is the last frame
  before the screen, frozen (the game renders the UI world instead of the level). Turning the head shows the frozen view
  world-locked; turning far shows its edge. A wrist screen's held frame keeps Shepard's forearm where it was raised.
- ME1's picture covers the 16:9 stage; the sequels' covers the window (their movies fill it), cut to the stage as the UI is.
- The squad member animates on both (the game ticks its own UI world here).
- The first frame of a figure screen is shown without the picture (the frame was drawn under the previous presentation).

**Not reached:** the armour locker on either game (Shepard's cabin is behind the Normandy's elevator; ME3's
`ShowPersonalizationGUI` opens nothing outside the cabin, section 11) and ME3's weapon bench itself (the loadout is the same
`WeaponSelect` movie). The route is the same for them: `Personalization` maps to `Inventory`, a figure screen.
