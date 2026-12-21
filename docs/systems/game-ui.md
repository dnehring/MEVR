<!-- SPDX-License-Identifier: MIT -->
# The game's UI in VR

Start and front end, the HUD, using things, the game pointer, the galaxy map, game screens in the room, the omni-tool menu. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Start and front end on one panel

- LE1 start and front end on one panel ([research/56](../../research/56-start-and-front-end.md), `core/vr/PresentationHold`, host
  `plugin/PresentationHold`; three `[MEVR]` seams in xr_session.cpp's decision): from start-up until the first load from the menus
  or 30 frames of a gameplay mode, every other mode is the menu (the flat panel, no second eye): the unreadable byte at start
  (Halcyon showed the title's 3D backdrop as plain VR for 1.5-2 s), the logos' movie mode, the title and its camera flight (6,
  which latched a cutscene: the 3D screen came and went); after the menus a load's -1 and 8 too. The camera's name latches a
  cine only when the byte is unreadable (Halcyon's own comment). Plain VR after another view waits 100 ms (the title's 6, 0, 7
  flashed the world for a frame). Log `presentation:`. **Since 2026-11-05 the front end is on the 3D cinema screen**
  (`[Cinematics] frontEnd = 1`, default; the owner: the flat panel's picture moved with the head, Halcyon keeps head look on
  there): the title and main menu a cutscene on the screen (`MevrBridge::FrontEndOnScreen`, `CineInputs::frontEndScreen` in
  `DecideCine`/`CineFinishDecision`, the second-eye gate as 6), head look parked, the title in stereo on a fixed screen; the boot
  before the title flat with head look parked (`FrontEnd::BeforeTitle`, `frontEndBoot`), movies flat at once, the load from the
  menus flat from its first frame. Checked on the fake headset. research/56 "The front end on the 3D screen".
  **ME2 and ME3 since 2026-11-18** (T18, research/56 "The sequels"): the same module through the common seams
  (`MevrSeams::FrontEndHold` ..., the game's mode mapped by `engine/GameAdapter.hpp`): the title on the 3D screen, the boot and
  loads flat; ME2's loads end in 0.3 s of mode 6, kept as the load (`HoldLoadTail`; it was a black 3D screen); ME3's title is
  its Movie mode over a live scene (its adapter in `d3d_capture.cpp UpdatePresentationState`). LE1's compiled code unchanged.

## The HUD

- LE1 HUD (Halcyon's renderer, Stereo 2): the game's UI draws go to a body-locked HUD panel quad,
  and a hand reticle on the aim ray replaces the crosshair (`src/plugin/HalcyonOverlays.cpp`,
  [research/15](../../research/15-hud.md)). Scaleform's non-"over" blend modes (multiply...) go there too,
  through a tint texture the panel's alpha is made from (they used to stay in the eyes: the doubled
  wheel). While the game's weapon or power wheel is up, its part of the UI (`core/vr/WheelCrop`:
  guessed, then measured once per session) is cut out of the HUD panel and shown on a quad of its
  own at the left / right hand ("wheel"). Toggles: `MELEVR.ini` `hudPanel*` / `handReticle*`, our menu's
  HUD & sights and Advanced > HUD placement, or the classic menu's HUD tab; the wheel panel's in `[Squad]`.
  With the hand reticle on, VR gameplay suppresses all registered Reticule panels independently of weapon/ray state (native sniper mode preserved), and the cockpit aim mesh parks and follows the eye owner across possession; `mevr reticles` reports both paths (research/44, 2026-11-07).

## Using things with A

- LE1 using things with A ([research/40](../../research/40-interaction.md), HostServices v21; `[Interact]` in `ASI\LE1MEVR.ini`):
  the game chooses what A uses in `BioPlayerSelection`'s native UpdateSelection (`0xC79D70`) from the player camera's
  `CameraCache.POV` (a cone around its forward, half its FOV, the distance-scaled selection angle, line of sight), which
  follows the body and the stick, not the head. `engine/SelectionGaze` (mod) hooks it and, for that call only, puts the
  head's world place and forward into the POV (put back in `__finally`, journalled; `gaze = 1`). The game's prompt is the
  HUD's target status widget at the top centre (name, action, the A glyph only in use range): `game/Interact` sends the
  selected object's place — above the rendered `Head` bone for characters (`BioPawn`), else above validated collision
  bounds (rejecting uninitialized, zero-extent or far-detached bounds in favour of `Actor.Location`, capped) — to the
  host (`setInteractLabel`), and `plugin/HalcyonOverlays` (LE1) / `plugin/HudPieceLayers` (LE2/LE3) cuts the widget's
  band (`vr::interact::DefaultCrop` / `vr::hud_pieces::DefaultLabelCrop`, or `crop`) out of the HUD panel onto a quad
  at the object, facing the eyes, `labelHeightDeg` (6, adjustable 30%–150% via HUD & sights > Prompt size) tall at any
  distance (`label = 1`; combat targets stay on the HUD unless `combatLabel = 1`). Logs `interact:`, `[MEVR-INTERACT]`;
  snapshot `"mod"."interact"`, a `label` layer.

## HUD pieces

- LE1 HUD pieces ([research/41](../../research/41-hud-pieces.md), HostServices v22 `setHudPieces`; `core/vr/HudPieces`, `game/HudPieces`,
  host in `HalcyonOverlays`; `[Hud]` in `ASI\LE1MEVR.ini`): the HUD's player status (health/shield arc, squad portraits, medi-gel;
  bottom CENTRE of the HUD) on a quad at the left wrist (`wristStatus`, `wristWidthM` 0.08, `wristOffset` in the left grip's axes),
  and the weapon panel (gun silhouette, heat strip, grenades; bottom left) over the gun's receiver (`gunStatus`, `gunBackM` 0.15,
  `gunUpM` 0.04; the mod publishes the anchor from the aim ray and `sights::GunTop`; raised to the eye, `sights::RaisedWeight`
  over 0.55 and back under 0.35, it leaves the gun for the HUD panel so the sights stay clear: the owner's QA, 2026-11-05,
  "I can't actually see through my iron sights"). Both masked out of the HUD panel (the panel
  shader takes three masks now); the radar and power bar stay. The HUD frame is ~1306 stage px tall and its bottom widgets are
  anchored to the frame's bottom, so the crops are bottom-anchored (`DefaultWristCrop`/`DefaultGunCrop`; `wristCrop`/`gunCrop` by
  hand). Logs `hud pieces:`, `[MEVR-HUD] ... wrist/gun`; snapshot `"mod"."hudPieces"`, layers `wrist`, `gun`.
- **The sequels** (one core, each HUD's bands: `vr::hud_pieces::Layout`, the bridge's `hudLayout`; host `plugin/SequelOverlays`
  through `plugin/HudPieceLayers`, capability `hudPieces`): ME2's squad block and weapon panel (research/le2-renderer-integration.md
  "Step 7", the Ammo-socket mount `gunSocketMount`, research/41 "ME2's ammo display"); **ME3's since lane BETA12** (2026-11-28,
  research/41 "ME3's HUD pieces"): the shield arc and health segments (x 452..828, the bottom 140..0) to the left wrist, the weapon
  panel (the ammo counts, the gun's picture, the clip bar: x 4..266, the bottom 120..6) on the gun at ME1's muzzle offset. ME3's
  HUD anchors its bottom widgets to the frame's bottom as ME1's does.

## The sequels' tutorial hints are off

**ME2's and ME3's tutorial hints are hidden in VR** (the owner, 2026-11-30, after LS15's "vault over the barricade" named a pad
button VR doesn't use: VR's vault is the double A at the cue, B is the reload). `game/TutorialHints` answers the hint system's two
questions as the game's own Gameplay option "hints off" would: `SFXGame.BioHintSystemBase.IsHintsOptionDisabled` true and
`SFXGame.SFXProfileSettings.AreHintsEnabled` false, both by a ProcessEvent post-handler (native callers: ME3's AreHintsEnabled is an
event) and a CallFunction answer handler (script callers: ME2's IsHintsOptionDisabled reads AreHintsEnabled from script). **The
level scripts' hints** (`BioSeqAct_ShowHint`: LS7's and LS15's) never ask that option (the owner still saw them, 2026-11-30): they
reach the GUI's ShowHint (ME2 `MassEffectGuiManager.ShowHint`, ME3 `SFXGUIInteraction.ShowHint`), which returns at once when the
native `SFXGameModeManager.ShouldAllowMessageUI()` says false, unless the hint is forced visible: that question is answered false
inside ShowHint only (`hints: a hint the game was about to show was hidden`). The player's profile (setting 67 on ME2, 62 on ME3) is never written. Only the hints: the levels' tutorial gates stay theirs
([research/le2-tutorial-gates.md](../../research/le2-tutorial-gates.md); the cover checks are `game/ScriptedCover`'s
`scriptedTutorials = skip`), and a barricade a level requires (LS15's is the only way on) is still crossed by the double A.
`[Game] hints = 1` gives the game's option back; not on ME1. Log `hints:`; ReflectCheck `CheckTutorialHints`.
**ME2's heavy weapon tips are the exception** (the owner, 2026-12-03): LS36's hint and the weapon wheel's tutorial hints show,
with our text naming the two-handed back grab (docs/systems/weapons.md "Body holsters"), while `[Holsters] heavyBackGrab` is on.
**So are the squad's lessons** (the owner, 2026-12-20: "the custom buttons not being obvious in me2"), always: Lazarus' LS65 hint
(srDefaultText 335129, "hold RB for the Power Wheel") says the right stick click opens the squad's powers at the right hand, point
with the hand or the stick, A orders; the game wheel's tutorial hints for Pull and Overload (338634, 338639, 338682, 338684) say
the same steps; Freedom's Progress' squad order hint (`BioD_ProFre_400Turrets` `Follower_Direction_Ambients`, 242463, "D-pad
left/right: separate waypoints") says hold Y, the left hand picks who, aim the arc, let go, double-tap Y to call them back
(docs/systems/squad.md). The table is `kRewrites` in `game/TutorialHints`; the ids were read from the installed `BIOGame_INT.tlk`
and the packages (`tools/conversation-scan --sequence`). Log `hints: <which> shown with ours (hint N; ...)`. Not run in the game
yet. ME3's hints are not rewritten (its ShowHint is another class; not asked).

## The game pointer

- LE1 game pointer ([research/42](../../research/42-game-pointer.md), host `plugin/GamePointer`, math `core/vr/GamePointer`; `[Pointer]`):
  while Halcyon shows the game as its flat quad (`menuFlat` mode 7, `galaxyFlat` mode 9; `flatCine = 0` keeps flat conversations and
  cutscenes out), a controller's aim ray on it is the game's mouse: the hit's UV is the window's client pixel (the backbuffer fills
  the quad edge to edge), sent as `WM_MOUSEMOVE`/`WM_LBUTTON*`/`WM_MOUSEWHEEL` posted to the game window (`moveMessages`) and as
  `SetCursorPos` (`setCursor`), `sendInput = 1` for clicks by SendInput (foreground only); the trigger latches 0.6/0.4, the right
  stick is the wheel (`wheelPerSecond` 6), a dot (`dotDeg` 0.6) 5 mm in front of the quad. Not while our menu, Halcyon's menu or
  the calibration is up. One `[MEVR]` seam: `MevrBridge::OnFlatQuad` from `xr_session.cpp`'s flat quad block. Which of the two
  mouse paths LE's Scaleform menus take is [verify]. The VR dialogue wheel (in the eye images) is not covered. Logs `game pointer:`;
  snapshot `"gamePointer"`, layer `gamepointer`. **The cursor and messages are posted from a worker thread** (`postThread = 1`,
  2026-11-03): the identical click posted from the Present callback was ignored by a Flash message box (research/51 section 8);
  `logMessages = 1` logs each. While its ray is on the flat screen (or on the galaxy hologram) the pad's triggers are kept from
  the game (a held RT blocked the box's click). **Touch** (research/53 section 6.2, Half-Life: Alyx's way, 2026-11-04): a fingertip
  (`touchTipM` 0.04 ahead of the aim pose) within `touchHoverM` (0.06) of a screen's visible part takes over from the rays, pressing
  at `touchPressM` (0.005) from the front, letting go past `touchReleaseM` (0.015); haptic tick on arrival, click on press; the
  world UI passes its crop as the touchable part (`NoteGameUiQuad`'s `touchArea`); `touch = 0` off. Rules unit-tested.
  **The pointer works the game's menus through their own GUI events** (2026-11-05, research/57 section 6, `[Pointer]
  gameCursor`): LE1's Flash screens put their mouse where `GetCursorPos` says (the client area scaled to the stage) and read it
  only on mouse input, posted messages never moved it and the Windows cursor can't leave the monitor (the game's window is
  taller), so until then the pointer's clicks landed wherever the game's cursor was. The host hooks `GetCursorPos` at attach and
  answers the pointer's point while it's on a game menu (not the galaxy map), and queues GUI events (`core/vr/GuiEvents`); the mod
  takes them (HostServices v30 `takeGuiEvents`) and sends them through `SFXGameModeBase.GuiKey` on the active mode (6 motion,
  50/52 the left button, 28/29 the wheel; `game/GuiCursor`): exact and at once, no real input, no window focus (tabs, the squad tab
  below the monitor's edge, rows, Equip and a swipe's scroll, checked in the game). Without a mod that takes them the host falls back
  to `SendInput` (a one-count nudge per move, buttons after it, dropped without focus; some clicks then landed a tap late).
  `mevr guimouse` prints the movie's mouse, `mevr guikey <event|w> ...` sends events. The wrist tap isn't taken while the fingertip
  goes for the wrist screen or the rail (`omni_rail::GoingForPanel`: the wrist sits in front of their lower part). A tap clicks where the finger touched (pinned through the tap); the hand a wrist screen is projected
  from neither touches nor points at it (`NoteGameUiQuad`'s `projectingHand`), nor at the omni-tool's rail.

## The galaxy map in the CIC

- LE1 galaxy map in the CIC ([research/51](../../research/51-galaxy-map.md) section 8, HostServices v26; `game/GalaxyMap`,
  `core/vr/GalaxyHologram`, host `plugin/GalaxyHologram` + `GalaxyHologramDraw`; `[Galaxy] hologram`, `inWorld`, `world*`): on foot
  near the console our hologram of the galaxy (from the 2DA tables) stands over the projector (the game's own projector hologram
  hidden); a trigger pick opens the map behind the scenes (`OnArtPlaceableUsed`; the sequence's 2.5 s `BioSeqAct_Delay_0` set to
  0.05 s), the view is held at Shepard's (`Camera.UpdateCamera` post-handler; Halcyon seams `MevrBridge::GalaxyHologram`/`GalaxyHeld`:
  mode 9 and the opening/closing mode 6 shown as on foot), the map's Flash movie hidden, and the pick made through the map's
  cross-hair (`Actor.SetLocation`) and a posted click. The game's travel question (its own message box) shows on the UI panel over
  the table, clicked by the game pointer. Walking away closes the map. **The cluster view's nebula, axes and rings are the map
  level's 3D scene, not Flash** (`BIOA_GalaxyMap_T`'s art; section 7's "all Flash" was measured at the galaxy level). **With the map open,
  the game's own map is a stereo window over the table** (section 8.1; `[Galaxy] window`, `windowWidthM`, `windowDepth`,
  `windowRound`: a disc like the projector's hologram, by default; `windowOnHologram`: lying where that hologram is, at its 29-degree
  tilt and 6 m size, measured live from `InterpActor_0`, by default; `windowBackdrop` 0.8: the map's space covers the room that
  much, as the full screen's starfield did, 0 see-through): two scene captures from the map camera (`game/SceneCaptureRig`,
  CineScreen's parallel cameras and crop), its Flash layer on the UI panel at the same place, the view held at Shepard's at render
  time only (`[MEVR]` seam `MevrBridge::GalaxyViewSwapBegin/End` around the main view's `CalcSceneView`). Tools: `mevr galaxy dump|where|pick|click|
  press|trace|input|movie|invoke|var|aim|use` (`use`: the console's own use, as A at it), `mevr props`/`setprop`, `tools/make-galaxy-pick-recording.py` (`--world`, `--snapshot`,
  `--panel-uv`), offline look `mevr-galaxy-preview`. Logs `galaxy hologram:`; snapshot `"galaxyHologram"` (objects' places), layers
  `galaxy-left`/`-right`.
  **A use that plays a call first** (Hackett's transmission, then the map; research/69 "Hackett's call and the surveyor, run
  again", 2026-11-11): the console's 4 s window holding the map's opening stays open while a conversation it began plays
  (`vr::galaxy_map::ConsoleUse`), else the map's first frame fell to the flat panel.
  **Travel/arrival return (2026-11-08, research/51 section 8.4):** the table reservation survives modes 8/5/6 while its
  captures pause; only mode 9 resumes it (the closing 0/6 bridge is separate). Re-project the console from the saved CIC
  frame, never the map/cinematic POV. A world/controller change discards the reference. All four levels keep the window
  and Flash panel even while captures warm up; planet info/buttons and the travel box use the game-thread GUI events.
  Halcyon's outgoing movie/latch and 100 ms VR-entry hold cannot send a returning map to its flat panel. Headset check pending.
- **The sequels' map on the projector** (`game/GalaxyProjectorFlow`, research/le2-galaxy-table.md; the owner's ME2 session
  2026-12-03): the disc is ME1's size (`vr::galaxy_map::SequelDiscRadiusM`: ME1's hologram 3.01 m x `windowScale`, its near edge
  kept 0.6 m ahead of Shepard's place) and, round on a wide game window, the window `aspect` x the diameter wide so the inscribed
  disc is that diameter (`WindowWidthForDisc`; ME2's 16:9 window had shown a 1.51 m disc). The projector is found in the world
  every 2 s on foot and mapped into the room every tick, so the map opens on it from where the player stands at that moment
  (mapped every 2 s, the owner's first opening of 2026-12-10 put the window 5.6 m ahead, where the projector had been from the
  deck below, while Shepard stood 2.2 m from it). Over a projector lower than ME1's look the window, its UI and the ray's plane
  are raised until the centre is at most `[Galaxy] windowDropDeg` (14, ME1's: 0.87 m below the eyes at 3.5 m) below the head
  (`SequelDiscLiftM`; ME2's lay on the console platform's floor, 1.8 m below the eyes at 1.7 m, 47 degrees: the owner,
  2026-12-10, "raise it a bit higher up ... like we had in Mass Effect 1"; 90 leaves it on the projector). The stereo converges on the nearest
  of the map's centre and its objects in view (`ConvergeAlong`: the relay, the selected one, the selectors), so a relay the
  camera passes never comes out crossed. ME2's depth of field stays on: `DepthOfField False` also drops the
  tonemapping (Halcyon's `[DOFWASH]`; the CIC was flat and overlit), and the map opening's fault with it on was the blur body's
  null velocity buffer, which the host's motion-blur guard never runs. Only without the guard does it go off at the map's opening.

## Game screens in the room

- LE1 game screens in the room ([research/53](../../research/53-world-screens.md), HostServices v27 `setWorldUi`; `core/vr/WorldUi`,
  `game/WorldUi`, host `plugin/WorldUi`; `[WorldUi]` in `ASI\LE1MEVR.ini`): research/53 audits all 35 of the game's screens (its GUI
  library, `BioSFManager.HandlerLibrary`). **Every flat screen goes in the room** (the user, 2026-11-04; `screens = all`; the front
  end stays flat). In game modes 7 and 10 (the bypass minigame) the mod reads the GUI manager's panels (`m_oCachedScaleFormManager`,
  `m_lstPanels`, each `nmTag` a library tag, only `IsVisible` ones); the first one of ours places the screen; any visible one not in
  `screens` leaves the stack on Halcyon's panel. **The equipment, XMods and squad screens' squad member** lives in the game's **UI
  world**, which the game renders and ticks only while a screen is full screen (research/57 section 7, `game/UiWorldFigure`, host
  `plugin/UiWorldFigure`, `[WorldUi] figure`, `figureOpacity`): the mod ticks it itself (its native Tick, vtable slot 104 =
  `0xB3B810`: the command queue the screen's `SpawnPawn`/`TriggerEvent` fill, then `UWorld::Tick` of it) and points a scene capture
  of ours with its `CameraActor_3`; the host skips that capture's Umbra camera query (a hook on `0x7526C0`) and gives it the UI
  world's FScene in the eye renderer's first field for its call (the capture loop's hook in `RenderLevers`), and the world UI panel
  draws its picture under the game's UI over the 16:9 stage. Shepard and Ashley switch with the screen's tabs (checked in the game).
  **The sequels' figure** (2026-11-28, [research/57 section 12](../../research/57-omni-tool-menu.md)): none of those five LE1 seams
  exists in their exes, so a figure screen (ME3's squad record and loadout, both sequels' armour locker `Personalization`, which is
  ME1's `Inventory` there) keeps asking for its UI world (`game/WorldUi` `KeepsUiWorld`: ME3's `m_bRequiresUIWorld`, ME2's
  `bFullScreen` left as the game set them) and the mod sends `State::figure = kFigureGameRender`; the renderer (`MevrSeams::
  WorldUiFigure`) renders the GUI mode with its flat menu render (one view from the game's own camera: a fixed picture, no head
  look), sends the screen's UI draws to our HUD panel, shows no flat panel but the last clean eye pair (the level held around the
  screen, its last released images with their own tags; held through the SOURCE_WAIT frames after it on ME3) and hands the
  frame to `MevrSeams::WorldUiFigureFrame`, which copies it (`plugin/UiWorldFigureSequel.cpp`, an sRGB view of an 8-bit frame);
  the panel draws it under the UI over the whole window (the sequels' movies fill it) at ME1's opacity, from the second frame of
  a figure stretch. Such a screen needs no view on foot (`CanPlaceWithView`: a mission's loadout opens before any). While it is up
  the controllers touch the screen and tap the wrist (Shepard's drawn arms aren't drawn or updated then). Logs `world ui: a screen
  of ours shows the game's UI world`, `ui world figure:`, Halcyon's `[MEVR-FIGURE]`; snapshot `"figure"` (host) and the world UI's
  `"figure"` (mod). A snapshot copies a held eye image from its last release (`test loop: the ... layer's image wasn't released`).
  A `bFullScreen` panel makes the game render that UI world (a blurred
  backdrop stage, its own camera) instead of the level: cleared on our screens while they stand in the room (journalled, put back
  if ours goes down). Shepard's view on foot is held at render time through the galaxy map's `CalcSceneView` seam; one `[MEVR]` seam
  in xr_session.cpp sets Halcyon's `liveWorldGui` while `MevrBridge::WorldUiActive()`. The game's UI goes to the HUD panel
  at native 1:1 resolution up to 2880 px (`world_ui::PanelScaleFactor`, 2x..4x only above 2880 px; raised from forced 2x on
  2026-12-12, taking the shop from 645x503 to 1335x1007 and Equipment/Squad from 896x503 to 1792x1007 at 0.029 ms GPU per
  blit), shown as the 16:9 stage's part (`DefaultCrop`; the shop's x 0.135..0.880), placed once per opening `distanceM` (0.95)
  ahead toward what it belongs to (the shop: its vendor, the pawn nearest `BioSFHandler_Shop.m_shop`; loot: the container or
  body its inventory belongs to; the minigame: its handler's `m_oDependent`; a screen a use opens: what A would have used) at
  counter height (`belowM` 0.50, capped for `Screen::Shop` to 0.22 m by `world_ui::RoomBelowM` so the 1.20 x 0.91 m shop
  window stays unclipped in view), `widthM` 1.20, its dark parts at `backdrop` 0.80. Screens whose Flash movie draws no
  background (`world_ui::NeedsWindowBackdrop`: `Screen::Shop`, whose 2D item preview `m_pShopImages2DA` sits on transparent
  pixels) receive a clean dark Mass Effect glass window backdrop and cyan hairline frame in `HudPanel.cpp`'s shader
  (`figureParams.z`, opacity `saturate(backdrop + 0.14 + border * 0.06)` = 0.94 at default `backdrop = 0.80`, zero extra
  swapchains or scene captures); the game pointer maps the whole window on its plane (`WholeWindow`). Mode 10 also needs the
  `[MEVR]` seam in render_hook.cpp's `SfrModeAllowsReplay`. Tools: `mevr panel`, `mevr gui <Equipment|Squad|Codex|Journal|Map|Menu>`,
  `mevr classes <text>`, `mevr instances <Class> [text]`, `mevr loot <n>`, `mevr lootcorpse <n>`. Eden Prime's real loot and minigame
  cases: research/53 section 5. Logs `world ui:`; snapshot `"mod"."worldUi"`.
  **Landing's PartySelect (2026-11-08, research/53 section 7):** saved foot views/use targets belong to one world/controller.
  A new planet's party screen can open without a foot view: room panel over its current camera, no old Normandy hold or
  UI-world figure. Admitted world GUI ownership ends the outgoing cinema presentation. Headset acceptance pending.
  **The bypass minigame is projected from the left wrist** (research/53 section 6, the omni-tool; Fallout 4 VR's Pip-Boy and
  Half-Life: Alyx's multitool holograms the pattern; `[WorldUi] wrist` (since research/57 every personal screen too), `wristWidthM`
  0.30, `wristAboveM` 0.06, `wristTowardM`, `wristFollow`, `wristBeam`; the menu's Comfort > Game screens > Omni-tool screens): the host places it each frame from
  the HUD's left wrist point (`WristPlace`: facing the eyes, its bottom edge 10 cm above the wrist across the line of sight), its
  frame only (`WristCrop`), unfolding over 0.18 s, a faint fan of light from the wrist (plugin/WristBeam, a `beam` snapshot layer;
  premultiplied in linear light); in the room without a tracked left controller. The State grew (size-checked, v27 unchanged). No
  auto-hack (dropped, the user). **Shepard's forearm wears the game's own omni-tool** while it's up (research/53 section 6.1,
  `[WorldUi] omniTool`, `game/OmniTool`: `BIOG_V_T_Omni_Tool_Z`'s orange gauntlet and display through
  `BioVisualEffect.CreateCrustEffect`, its particle systems moved onto Shepard's mesh at the same bones, since the minigame's
  `bPlayersOnly` ticks only the player's actors); arm IK runs while a wrist screen is up (`view_anchor::Hold`, the on-foot frame,
  with its saved floor reference and scale; the rendered hold carries the corrected base, research/58 section 7); ME3's pause
  poses nobody, not even the player, so there the mod poses Shepard itself each paused tick (`game/PausedBody`,
  `core/vr/PausedBody`: `ForceSkelUpdate` on his mesh while `bPlayersOnly` is set and the pose writer wrote nothing for two
  ticks; shared code, idle on ME1 and ME2; `mevr pose paused [on|off|auto]`, log `paused body:`, research/le3-menu-pause.md);
  the screen and its now orange fan project from the display's rendered place (`State::emitter`, grew again), `wristAboveM` 0.10.
  Half-Life: Alyx's way is the model for working it by hand. `mevr skillgame start [type] [difficulty] [n]` opens the minigame on any placeable without a save
  (the level's `BioSkillGame.InitializeSkillGame`); `mevr panel SkillGame invoke PreGameButtonBOnPress` cancels it. **The puzzle is played with a touch d-pad**
  (research/53 section 6.3; the user, 2026-11-05: "We may need a large d-pad asset"): the game's own puzzle (`GUI_SF_SkillGame.PCMiniGame`:
  a marker from outside three turning rings to their centre; up/A/X a ring in, down/B out, left/right turn it while held; red blocks
  send it back to the start, orange ones are walls) takes the game's d-pad GUI events (`CONTROL_UP` 11 ... and their releases 30-33
  through `SFXGameModeBase.GuiKey`), and any mouse motion on it turns the marker without end (a ray anywhere on the window spun it
  2.9 rad/s). So while the handler's `m_bGameActive` is set (the manual override; `world_ui::State::puzzle`, a former pad byte, same
  size) the host keeps the game pointer off every quad of the game's and doesn't answer `GetCursorPos` until a second after the last
  frame of play (`game_pointer::HoldOffForPuzzle`; a hitch once brought Halcyon's flat panel back for a frame), the mod sends it only
  pad events (`game/GuiCursor`), and a 0.17 m d-pad stands to the right of the screen (host `plugin/OmniPad`, rules `core/vr/OmniPad`,
  `assets/menu/omnipad.rml`/`.rcss`, the puzzle's own colours): the right fingertip or a ray and trigger holds an arm (the 45-degree
  sector around the centre), sliding to the next arm changes direction; `[OmniTool] pad`, `padSizeM`. Checked on the fake headset:
  replayed fingertip presses turned the marker (right held 3.3 s: pi/2 to -3.06 rad) and moved it a ring in. Logs `omni-tool pad:`, `world ui: the bypass puzzle started`;
  snapshot `"omniPad"`, layer `omnipad`; offline `mevr-menu-preview`'s `pad-*.png`.
  The skill `game-screen-to-hologram` is the recipe for the next screens.

## The omni-tool menu

- LE1 omni-tool menu ([research/57](../../research/57-omni-tool-menu.md), 2026-11-04, the user: "the entire menu system available via
  omni-tool", "a menu on the left side to allow selecting all of the different menus"): **every personal screen is projected from
  the left wrist by default** (`[WorldUi] wrist` lists SkillGame, Inventory, XMods, CharacterRecord, Specialization, Journal, Codex,
  Map, MenuBrowser, Options, Save, Load; an old file's `SkillGame` alone moves once, marker `wristMenuWidthM`; a screen a use opened,
  a locker's equipment, still stands by what was used: `world_ui::OnWrist`; `wristMenuWidthM` 0.70 for a whole stage (0.55 until
  2026-11-05, the user wanted them larger; an old file's 0.55 moves once, marker `figure`; the menu's Wrist screen size slider),
  `wristWidthM` 0.30 the minigame's frame; the menu's row is Comfort > Game screens > Omni-tool screens). **A rail of the game's screens stands to its
  right** (2026-11-08: the right hand can reach it without crossing the screen; `[OmniTool] railSide = right | left`, default right;
  `core/vr/OmniRail`, host `plugin/OmniToolRail`, `assets/menu/omnitool.rml`/`.rcss`, `[OmniTool]` enabled/tap/aloneHeightM).
  **2026-11-09 headset follow-up:** every reveal waits for the screen's 0.18 s unfold, then slides from `Tucked` at the
  selected edge for 0.43 s with cubic smoothstep ease in-out (peak about 0.83 m/s for 0.237 m). An existing standalone rail fades in
  place over 0.10 s; it never travels across the screen. `Exposed` clips both the drawn and hit quad; pose/crop changes do
  not redraw RmlUi. Reveal opacity is constant; standalone power/fade opacity is quantized to eighths. Real elapsed time
  is uncapped; the completion log gives distance, duration, frames and elapsed time. Tab backouts retain the slide.
  `hud_pieces::Pieces` keeps its existing size: in modes 7/10 with a wrist screen and a held on-foot view, `FillBody` uses
  `world_ui::WristTrackingFrame` (`gHold.footFrame`), never the GUI camera. The rail, game screens and bypass pad all use
  `BodyFingertip` from those bones (controllers as fallback); the left projecting hand stays excluded. Each logs a touch
  source change. `core/vr/OmniPower` retains the 0.60 s dim-to-full rise and initial subtle flicker for the gauntlet/fan.
  `game/OmniTool` logs read-only discovery at the first wake per session and on `mevr omnitool params`: cache empty vs
  unavailable, adopted systems, template emitters, LOD0 modules and their reflected particle-parameter distributions,
  InstanceParameters, emitter/mesh materials and MIC scalar/vector names/values/parents. It tries initialized effect-cache
  targets, otherwise direct brightness/color particle inputs through PSC SetFloat/Vector/ColorParameter (preserved baselines),
  otherwise an already effect-owned MIC brightness scalar. Shared package materials are read only. Calls use runtime::Call
  on the game thread; no new direct engine writes. Missing inputs keep full brightness and explain the fallback.
  Reflection inventories/parameters have ReflectCheck rows, including dynamic module distribution fields. Actual bindings
  and coverage of both gauntlet pieces still require the next play log and headset. Host and mod must be built together;
  existing size-gated State/Pieces ABI is unchanged by this follow-up. Research/57 section 9 records the evidence boundary.
  since 2026-11-07, HostServices v34 carries explicit `Origin::OmniRail` through the request and backout path: an admitted rail
  opening and its related personal panels skip remembered-use anchors and use the wrist (`wristFollow` still applies; missing
  controller falls back to the room). Every eligible request reserves presentation immediately before `Show*Gui`/`ShowMenuGui`:
  separate from `State.active`, 500 ms bounded, matched by request ID and visible screen, cancelled on failure, rejection or unload.
  Pending mode-7 permission suppresses the flat branch and bypasses PresentationHold; clean eyes wait for UI redirection.
  Heartbeat `world ui: reservation Presents ..., flat-panel frames during reservation ...` counts every Present (expected 0).
  Its entries are Squad, Equipment, Map, Journal, Codex, Computer, Close; a second RmlUi context of the main menu's library (`menu::Ui` allows one
  per document now), `vr::game_pointer::Pointer` on its quad (ray and trigger, or the fingertip), its trigger kept from the game
  (`omni_rail::OwnsTriggers`). **Tap the left wrist with the right index fingertip** to open it alone on the wrist (4 cm from
  8 cm, not with a gun drawn; `omni_rail::Tap`), **at a target button on Shepard's drawn left forearm, measured from his drawn
  right index fingertip** (2026-11-05: the first headset try found nothing to aim at; the user: "I want it to be the wrist
  target"): the mod sends the arm bones each tick in `hud_pieces::Pieces` (size-checked: host and mod deploy together), the
  target 30% from the wrist to the elbow lifted 3.5 cm toward the eyes (`omni_rail::BodyTarget`/`BodyFingertip`); the
  controllers when the arms aren't drawn first person (`[OmniTool] tapOnBody = 0`: always); faint orange with the wrist raised,
  brighter with the right hand near, cyan and a tick in tap range (`omni_rail::TargetLookFor`; log `omni-tool rail: a reach for
  the wrist target`, each try's closest approach; snapshot `"omniRail"."target"`); it shows by itself beside a screen of its own; a tap or Close shuts it and the
  screens. Its entries go to the mod through the main menu's request slot (`main_menu::PutGameRequest`, `game_menu::Action` 3..8):
  `game/GameMenuRequest` backs out of the screen up with the player's B as the game hears it, **`SFXGameModeBase.GuiKey(13)` on the
  active mode** (it hands B to the GUI manager, which offers it to every handler on the stack and closes through
  `MassEffectGuiManager.HidePauseMenu`/`HideBrowserWheel`; B to the focused panel's handler alone never closed anything: research/57
  section 3), 4 ticks apart, at most 6, until the game leaves mode 7, then calls `SFXGameModeBase.Show<Screen>Gui(true)` on the mode
  that has the input (no mode overrides them; in mode 7 only the Flash wheel opens screens); Computer (the pause menu, which the game
  won't open over its screens) the same way. A screen taking over inside mode 7 is a new world-UI opening (placed, labelled, unfolded
  again). Wrist screens never look wider than 60 degrees (`world_ui::WristNearest`). **Checked on the fake headset 2026-11-04** (a
  replayed wrist tap and a fingertip press on the rail, `tools/make-wrist-recording.py`): all six entries and Close, one B each.
  [verify] with a person: the tap's distances, legibility. Logs `omni-tool:`, `omni-tool rail:`; snapshot layer `omnirail`; offline look `mevr-menu-preview`'s
  `rail-*.png`. **Replays with controller poses move the real cursor** when a screen falls back to the flat panel (the game
  pointer's `SetCursorPos`): `[Pointer] setCursor = 0` for such tests. `mevr omni <equipment|squad|map|journal|codex|computer|
  close|holster>` hands the mod the request an entry gives (no hand on the rail). **The tap shows the game's omni-tool too**
  (2026-11-04, the user): while the rail is shown the host sets `kOmniRailOpen` (4) in `HostServices::mainMenu`'s bits (no version
  change), and on foot with no screen up the mod's `world_ui` keeps `omni_tool::Tick` on (`[WorldUi] omniTool`); log `world ui: the
  omni-tool's rail is open on foot`. The rail alone is still placed from the controller's wrist, not the display [verify].
  **The rail is drawn with ME1's own art** (research/57 section 5; the user, 2026-11-04: "ME1's screens, exactly"; hand-drawn
  imitations were rejected twice): the mod (`game/GameArt`) copies six of the game's Scaleform movies' `RawData` to
  `%LOCALAPPDATA%\MEVR\gameart` once per level (the player's own data: **never commit or ship game art**); the host
  (`plugin/RailArt`, `core/gfx`: a GFx reader, a CPU rasterizer with morph shapes and nine-slices, DefineFont3 to TrueType)
  registers Biomass, Tigensu and Myriad with RmlUi ("ME1 Biomass"...) and makes `mevr:me1-tab*` (PC_Journal's `leftTab` states,
  the game's orange on hover) and `mevr:me1-panel` (PCInventory's frame #324, its title notch at native size); `art` on the
  document's body switches the RCSS to them, else the rail's own look. Offline: `mevr-menu-preview --gameart <folder>`,
  `mevr-gfx-dump`. A second `menu::Ui`'s Shutdown releases RmlUi's render managers before its renderer (RmlUi's rule).
