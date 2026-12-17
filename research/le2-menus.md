<!-- SPDX-License-Identifier: MIT -->
# ME1's menus on ME2 (M4, lane D)

Date: 2026-11-14, lane D of [the continuation plan](../docs/le2-continuation-plan.md) (M4: our main menu, the guided
calibration, the omni-tool). The rule (the owner, 2026-11-14): "The Omni tool to open up the menu, that should be exactly the
same, though I recognize that the model for the Omni tool will be different in Mass Effect 2. Same with our custom launcher
menu for when we're in the game, same for the calibration." So: the same modules, documents, styles, fonts, haptics and
defaults as ME1; each deviation below names the ME2 fact that forces it. Everything is ME2's exe 2.0.0.48602.

**How ME2's script was read** (game code: keep the output in a scratch folder, never in git):
`local-tools\le2-inspection-root\conversation-scan.exe "<ME2>\BioGame\CookedPCConsole" <out.txt> --game LE2 --script
<Class.Function>` (the same tool with `--game LE1` and ME1's CookedPCConsole for ME1's). Engine names against ME2:
`python tools/le2-name-audit.py game/<Module>` (research/le2-vrik-audit.md).

## M4.1: our main menu on ME2

### What runs where

The menu is the same code as ME1's: `plugin/MainMenu` (the quad, the pointer, the pad, the backdrop, the first run),
`plugin/MainMenuSettings` (what each row drives), `plugin/menu/*` (RmlUi through the `mevr-menu` library) and the document
`assets/menu/main.rml` + `main.rcss`. CMake builds them into the LE2 host with `MEVR_MAIN_MENU` (on by default) and defines
`MEVR_WITH_MAIN_MENU` there too (`mevr_add_plugin`, the LE2 block: "Our main menu and the guided calibration on ME2").

ME2's glue is one file, `plugin/MenusLe2.cpp` (LE1's is spread over `plugin/HalcyonBridge.cpp` and `plugin/HalcyonOverlays.cpp`;
ME2's bridge, `plugin/HalcyonLe2Bridge.cpp`, is lane B's, so it only calls in). Step by step, what a frame does on ME2:

1. `ME2VR::MevrBridge::OnSessionCreated` (bridge) -> `menus_le2::OnSessionCreated`: the runtime's and headset's names
   (`xrGetInstanceProperties`, `xrGetSystemProperties`) for the top bar and `calibration::SetSystem`.
2. `OnFrameBegun` (bridge) keeps `live` (the player's own sample) before `testloop::OnFrameBegun` may put a replay's in its
   place, then publishes what `menus_le2::OnFrameBegun` returns: the interaction profile every 90 frames
   (`calibration::SetProfile`), `calibration::NoteControllers`, `main_menu::NoteControllers`, `calibration::NoteFocused`;
   the controllers hidden while the calibration runs or our menu is open (`calibration::Hidden`), else with the
   calibration's manual offsets (`manual_calibration::Apply`), as LE1. The both-sticks hold (`gamepad::UpdateStickChord` on
   `live`, never a replay's) toggles our menu, closes Halcyon's, or cancels the calibration; a tap takes a snapshot.
3. `OverlayLayers` (bridge, after the vignette) -> `menus_le2::Layers`: the head located in the app space at the frame's time
   (`xrLocateSpace(VIEW, appSpace)`: ME2's flat panel submits no eye views, so the projection can't give it), the eyes from
   the projection layer when there is one; then the calibration's quads (alone while it runs) and our menu's (alone while
   open), the same composition as LE1's `HalcyonOverlays`.
4. `MergeMotionControllers` (bridge, Halcyon's XInput hook): `menus_le2::PadWanted()` keeps the hook going without motion
   controllers; `FilterPad` makes the pad neutral while our menu or the calibration has it (a real pad's state goes to
   `main_menu::NotePad` for navigation) and, after, keeps what was held at the close from the game until let go
   (`gamepad::CloseLatch`), as LE1.
5. `OnSwapChainPresent` (bridge, every Present of the captured swap chain) -> `main_menu::OnPresent`: the watchdog that
   closes a menu not drawn for a second, and the request file (below).
6. `OnRecentered` -> `main_menu::Recentered`, `calibration::Recentered`.

ME2's seams (`src/halcyon/le2`, marked `[MEVR]`):
- `me2_menu.cpp` `PollInsert`: the menu key goes to `MevrBridge::OnMenuKey(ownMenuOpen)` first (`menus_le2`): without Ctrl or
  Shift and with Halcyon's menu closed it toggles **our** menu; otherwise Halcyon's toggles as upstream (Ctrl or Shift + `\`
  opens its own), exactly LE1's `MevrBridge::OnMenuKey`.
- `ApplyMevrBaseline`: `MenuKey` Insert (upstream's default) becomes `\` (VK 220), ME1's key (LE1's deploy writes
  `menuKey = 220`); a key the player bound stays. Log `[MEVR-BASELINE] ... the menu key \ (MenuKey; upstream Insert)`.
- `MenuWndProc`: also swallows the desktop's mouse and keyboard while our menu is open (`MevrBridge::MainMenuOpen`), as
  LE1's Halcyon does.
- `ME2VR::Menu::SetOpen(bool)` (what its key does: load its values, save them on closing, recenter), `SaveSettings()`
  (`SaveValues`, MELE2VR.ini) and `GetMenuKey()`, for `plugin/RendererLe2.cpp`.

The renderer interface (`plugin/Renderer.hpp`) gained: `SetOwnMenuOpen` on ME2 (was a no-op), `OwnMenuKey()`,
`RequestRecenter()` (LE1 `MELEVR::Menu::RequestRecenter`, ME2 `Me2Xr::Recenter`), and `MenuRows` / `GetMenuRows` /
`SetMenuRows` / `SaveOwnSettings` for ME2's renderer rows (LE1 answers none: its rows edit Halcyon's `VrConfig` directly).

The host's services on ME2 (`plugin/ModLoader.cpp` `WithMenus`, LE2 only): v15 `calibration`, v16 `mainMenu`, v19
`takeGameMenuRequest`, the same functions as LE1's `WithLe1Modules` and `WithGameMenuRequest`.

### The rows on ME2

`MainMenuSettings.cpp` is one file for both games: `MEVR_MENU_LE1` (the LE1 host) compiles the parts that drive LE1-only
modules (Halcyon's `VrConfig`, its profiles and render size, `plugin/Colour`, `plugin/Voice`, `plugin/OpenAlSoft`,
`plugin/PerfProbe`, MEVR Setup's requests, the camera alignment of Halcyon's VR hands tab); ME2's host compiles the rest
plus ME2's renderer rows. The menu sets `le2` (a schema flag, `core/vr/MenuSettings`) on ME2, and the document greys out
(`data-class-disabled="le2"`, the existing `.disabled` style) what ME2 doesn't have yet, with "Not on Mass Effect 2 yet." on
each greyed group and one line at the top of the controller guide. On LE1 `le2` is 0 and nothing changes: the 91 PNGs of
`mevr-menu-preview` are pixel-identical with the old document (A/B with the same binary); `mevr-menu-preview <out> --le2`
also writes `le2-section-*.png` and `le2-advanced-*.png`, the pages as ME2 shows them.

| Row (key) | On ME2 | Why |
|---|---|---|
| Game menu (top bar) | ME2's pause menu: `SFXGameModeBase.ShowMenu` on the mode that has the input | ME2's Start (`ShowMenuGui` doesn't exist: ME2's pause menu is the browser wheel, `MassEffectGuiManager.ShowBrowserWheel`) |
| Holster (top bar) | `SFXGameModeDefault.TryHolster` | ME2's only ever holsters (`SetActionState(0)`, refused in combat, mid-reload, while a power runs): no "drawn?" check |
| Resume, Recenter, Snapshot, Record | as ME1 | Recenter: `Me2Xr::Recenter` |
| Pause while open (`pause`) | `[Menu] pause`, game/MenuPause on ME2 (below) | |
| Camera shake, Running sway | `[Comfort] screenShake`, `viewShake` (lane C's game/CameraShake on ME2) | "Low" is off on ME2 (its shakes are camera modifiers: on or off) |
| Fingers, Recoil buzz, Aim assist, Gun kicks | `[Hands]` (lane C's modules on ME2) | |
| Body & calibration: Calibrate, Play position, Measure, manual calibration, hand-model angles | as ME1 (M4.2) | Measure writes `[Arms] measure*` through `plugin/ArmSample` (ME2 has no VR hands tab) |
| Advanced > Tracking: Smoothing | ME2 `[VR] HeadLookSmoothing` (MELE2VR.ini) | |
| Advanced > Tracking: Flat screen width | ME2 `[VR] MenuScreenSize` | |
| Advanced > Graphics: Desktop mirror | ME2 `[VR] MirrorPresentEvery` (0 = every 8th) | |
| Comfort: Turning group, Walk toward, Physical crouch | greyed | game/Comfort and game/Posture are ME1's only (M6) |
| Comfort: Conversations and cutscenes | 3D screen or flat, with width, distance and depth controls for the 3D screen | `[Cinematics]` in `ASI\LE2MEVR.ini`; see [ME2 cinema](le2-cinema.md) |
| Game screens (in the room, omni-tool screens, galaxy hologram) | greyed | M4.3 / M6 |
| Controls: Weapons (holsters), Left trigger, grenades and melee, Vent, Steady view, Draw speed, Mako | greyed | holsters wait for lane B3's host side; ME2 has no grenades nor heat (research/le2-vrik-audit.md); the rest ME1's modules (M6) |
| Voice, Sound pages | greyed | plugin/Voice, plugin/OpenAlSoft and their mod modules are ME1's (ME2 plays through Wwise) |
| Display: Colour (profile, the five sliders, hold A to compare) | as ME1 (since 2026-11-14, lane D2) | `[Colour]` / `[Colour.<headset>]` in `ASI\LE2MEVR.ini` through `plugin/Colour`, which is in the LE2 host since fc24c20d (ME2's eye copy and HUD panel); the same profiles and Auto's choice per headset |
| Display: Image quality, Optional content | greyed | the render size, FSR and the levers are LE1's renderer's; MEVR Setup for ME2 is M7.2 |
| HUD & sights | greyed | lane B3's HUD panel, reticle, HUD pieces and sights |
| Advanced: Recenter key | greyed | R is ME2's reload: `ApplyMevrBaseline` turns the key off (the row says so) |
| Advanced: Depth of field | greyed | ME2's `[VR] DisableDof` drives nothing since upstream hid it (its GamerSettings write took the tonemapping off: me2_menu.cpp `[DOFWASH]`) |
| Advanced: Performance, Game UI, Profiles; Diagnostics' Report, Measure frame timing, Reset | greyed | LE1's renderer, MEVR Setup (M7.2) |

**2026-12-16: the rows whose modules came to the sequels since are no longer greyed** (Game screens; Weapons: grip holds,
holsters, buzz; Physical melee, without ME1's grenades; Steady view; Draw speed; Prompts at the object; Sights; the report's
latest snapshot). ME3 also ignored every write from the Voice, Thespian and Game screens rows
(`UnavailableInLe3Presentation`, from before those modules ran there); that guard is gone. Still greyed: Left trigger (one
choice on the sequels: the game's wheel), Vent, Mako, the hold-to-talk key, Sound, Steady cutscenes, HUD placement, the scope
picture's colours (the sequels' captures take no post-process), the Recenter key, Depth of field, the right eye's edge, View
shape, Small-object culling, Dynamic shadows, Profiles, Conversation wheel, Mission overlays, Optional content, Measure frame
timing, Reset.

### The pause on ME2

ME2 has no `Engine.WorldInfo.PauseGame`. ME1's is one line, `bPlayersOnly = bPause` (LE1's script), and ME2's own weapon
wheel does the same (`SFXGameModeWeaponWheel.Activated`: `Outer.WorldInfo.bPlayersOnly = TRUE`; `Deactivated`: `FALSE`;
`MassEffectGuiManager.ShowBrowserWheel` keeps the value it found and sets it). So `game/MenuPause` on ME2 writes
`Engine.WorldInfo:bPlayersOnly` through the reflection layer (`ue3::kEveryGame`), journalled (`MenuPause.bPlayersOnly`), and
puts back the value it found. Log `menu pause: the game paused (...; WorldInfo.bPlayersOnly on, as ME2's weapon wheel)`.

### Opening the menu: the both-sticks hold first

The owner, 2026-11-14: "Keep them greyed until I can see them" (the rows above stay greyed) and "We'll maintain the same key,
but always prioritize the L3 + R3 stick click". So `\` stays ME2's menu key (as ME1's), and holding both stick clicks is the
primary way and always wins:
- **The chord** is ME1's, game-independent in `game/GamepadMapping` (host side, both hosts): `UpdateStickChord` on the
  player's own sample (`live`, never a replay's) in `menus_le2::OnFrameBegun` (LE1: `HalcyonBridge`'s `OnFrameBegun`): both
  held `kStickHoldMs` (400 ms) toggles our menu (or closes Halcyon's, or cancels the calibration); a quick tap of both
  (`kStickJoinMs` 100 ms to join, `kStickTapMs` 300 ms to let go) is a snapshot.
- **Neither click reaches the game while it might be the chord.** L3: `FromControllers` always gates it (`GateClick`,
  `Latches::leftClick`): held back `kStickJoinMs`, never sent once the other click is down, a quick click alone sent as a
  `kRbTapMs` press after it. R3: the same gate with `Options::gateRightClick` (`Latches::rightClick`, 2026-11-14), **set
  by ME2's pad path only**: on LE1 R3 still reaches the game at once (Halcyon's double-click recenter reads it, and ME1's R3,
  the scope's zoom step, does nothing in Halcyon's view), so ME1 is unchanged. The mod's uses of R3 (`RbFromStickClick`,
  `PowerHoldFromStickClick`: the power wheel only after 300 ms alone) already refuse a press with the other click down.
- **What ME2's pad path must call** (lane B3's `ME2VR::MevrBridge::MergeMotionControllers` in `plugin/HalcyonLe2Bridge.cpp`,
  when ME1's merge comes over): `game::gamepad::FromControllers(controllers, latches, options)` with `options` from the mod's
  flags as LE1's (`FromFlags`) **and `options.gateRightClick = true`**, on the `controllers::Latest()` sample (its `timeMs`
  is the gate's clock), then `menus_le2::FilterPad` as today. Until then ME2's bridge calls `FromControllers(controllers,
  gLatches)` (default options): L3 is gated, R3 is not.
- **The controller guide** names the hold first and the key second ("press and hold both thumbsticks, or press `\` on the
  keyboard"): `menu_key`, the key's name on the layout (`KeyName`: LE1 `menuKey`, ME2 `renderer::OwnMenuKey()`), in both
  games' guide.
- Checks: `TestStickChordFirst` (mevr-tests): R3 first or L3 first, held 0.5 s: one hold, neither click seen by the game; a
  quick tap of both: one snapshot, neither click seen; R3 alone: seen 100 ms after the press, a tap as a short press after it;
  R3 held alone past the join window then L3: R3 lets go, L3 never seen, the hold still fires. Live controllers in the
  headset: notes/headset-checklist.md section 5.

### Opening the menu by script

`%LOCALAPPDATA%\MEVR\mainmenu.request` (development builds, or `[Debug] requests = 1`; read once a second on the Present
thread, then deleted): `open [section]`, `close`, `toggle`, `rail` (the omni-tool's rail opened or closed as a wrist tap
does; it stands only on a tracked left controller), or `press <id>` (a button of the open menu clicked by its element id, as
the pointer's trigger would; refused while the menu doesn't show it: research/28 "Leave"). Log `main menu: request file: '<line>'`. A replay's stick
clicks never open the menu (the stick chord counts the player's own), so scripts use this; the menu's rows are then worked
with `tools/make-menu-recording.py` and `tools/replay.ps1 -Inputs` as on ME1.

## M4.2: the guided calibration on ME2

`plugin/Calibration` and `plugin/CalibrationDraw` build into the LE2 host unchanged but for two host functions that moved to
game-independent ones: the haptics and the floor through `plugin/XrHost` (LE1's `halcyon::RequestHaptic` and `Floor` only
forwarded there) and the T pose's arm sample through `plugin/ArmSample` on ME2 (LE1 keeps `MevrBridge::TakeArmSample`, which
also updates its VR hands tab). The mod's `game/BodyCalibration` is game-independent (it reads `[Calibration.<key>]` from
`LE2MEVR.ini` once the host's v15 state names the key) and lane C's arm IK and weapon frame already ask it.

## M4.3: the omni-tool

### The entries open ME2's screens (built, checked)

ME2 has no `Show<Screen>Gui` (`ShowSquadGui`, `ShowJournalGui` ... are ME1's). Its squad, journal, codex and map screens are
pages of its pause menu, the browser wheel ("Mission Computer"). So `game/GameMenuRequest` on ME2 (`StepPage`, a tick at a
time):
1. Not in the GUI mode (7): the pause menu, `SFXGameModeBase.ShowMenu` on the mode that has the input (on foot or a vehicle),
   as the Game menu button does; then wait.
2. In mode 7: the browser wheel's handler: `MassEffectGuiManager.m_oBWHandler`, empty on the PC, so the manager's native
   `GetBrowserHandler()` (the handler of its `MenuBrowser` panel). The GUI manager is `PlayerController.m_oCachedScaleFormManager`.
3. Its `lstPages` (config): `0: Save (type 1), 1: AreaMap (type 0), 2: CharacterRecord (type 2), 3: Journal (type 4),
   4: Codex (type 5), 5: None (type 7), 6: Options (type 6), 7: None (type 8), 8: Load (type 3)` (logged once:
   `omni-tool: ME2's pause menu pages: ...`). The page by Type (`MEBrowserWheelSubPages`: Map 0, CharacterRecord 2 = the
   squad, Journal 4) or, the codex, by its tag.
4. `BioSFHandler_BrowserWheel.ShowSelectedPanel(nPanel, oManager)`: what the wheel's own buttons call (its `HandleEvent`
   case 1). Log `omni-tool: opened the squad screen (ME2's pause menu page 2 through
   BioSFHandler_BrowserWheel.ShowSelectedPanel)`.

Equipment stands down on ME2 (no equipment screen outside its lockers: logged). `mevr omni <squad|map|journal|codex|computer|
close|holster>` is on ME2's console now. Checked on the fake headset (stretch `20261114-223915-lane-d-squad`): `mevr omni
squad` opened ME2's pause menu and then its squad page (the snapshot's flat panel: VR Shepard, Level 2 Soldier, the powers,
Miranda and Jacob). `reflect: 291 of 291`.

**Closing them** (lane D2, 2026-11-15): `CloseScreens` (the rail's Close, a closing tap) is ME1's back-out, the player's B
through `SFXGameModeBase.GuiKey` on the active mode, a few ticks apart, until the game leaves mode 7. ME2's `GuiKey` is ME1's
(`Outer.GetScaleFormManager().HandleInputEvent(Event)`) and its `BioSFSharedBase.BioGuiEvents` enum is ME1's order
(`BIOGUI_EVENT_BUTTON_B` = 13), read with `conversation-scan --script SFXGameModeBase.GuiKey` and `--script
BioSFSharedBase.BioGuiEvents`. Its handles (`GuiKey`, `BioSFHandler.HandleInputEvent`, `BioSFManager.m_FocusPanel`,
`BioSFPanel.nmTag`, `m_DefaultHandler`) reach every game now (`ue3::kEveryGame`), with LE2 rows in `engine/ReflectCheck`.
In the game: `omni-tool: backing out of 'CharacterRecord' (B through SFXGameModeGUI.GuiKey, 1 of at most 6)`, then
`'MenuBrowser'` twice, `the game's screens are closed (game mode 0)`.

### The rail on ME2 (built, checked 2026-11-14/15)

ME1's module, no copy (`plugin/OmniToolRail`, `assets/menu/omnitool.rml`/`.rcss`), in the LE2 host's `MEVR_MAIN_MENU` block
of `CMakeLists.txt` with what it needs: `plugin/RailArt` and `core/gfx` (ME1's art), `core/vr/OmniRail`, `core/vr/GamePointer`
(its pointer), `core/vr/HudPieces` (the wrist point and the mod's arm bones) and `plugin/WorldUi`'s host side (the screen it
stands beside; its `MELEVR::MevrBridge` seams are LE1's only, `#if defined(MEVR_WITH_HALCYON)`). Changes to shared code:
- `OmniToolRail.cpp`: `halcyon::RequestHaptic` became `xr_host::RequestHaptic` (LE1's forwarded there already: the same
  pulses), no LE1 header.
- `plugin/MenusLe2.cpp` `Layers`: the rail's quad and the tap's target after the calibration's and before our menu's, as LE1's
  `HalcyonOverlays`: the eyes are the head located in the app space; the wrist is `hud_pieces::WristPoint(left grip, [Hud]
  wristOffset)` (`[Hud]` read from `ASI\LE2MEVR.ini` within a second of a change, ME1's default `-0.03 0.06 0.05`); the display
  is the mod's world-UI emitter (`vr::world_ui::LatestEmitter`, none on ME2 until the mod's `setWorldUi` is served: the rail
  then stands at the controller's wrist); Shepard's arms and the drawn gun from `hud_pieces::Latest()` when the mod's HUD pieces
  reach the host (HostServices v22; not served on LE2 yet: the tap and the rail's touch use the controllers, logged `omni-tool
  rail: touch from the controller (no body)`).
- `FilterPad`: the triggers are kept from the game while the rail owns them (`omni_rail::OwnsTriggers`), as LE1's pad merge.
- `main_menu::ModFlags` reports `kOmniRailOpen` on both games: the mod's `world_ui` puts the game's omni-tool on Shepard's arm
  while the rail is open on foot.
- `Frame::gameScreenUp` (new): a game screen is up that isn't a world-UI screen. ME2's screens stand on Halcyon's flat panel
  until their wrist placement (step 3 below), so `MenusLe2` sets it for `gameMode == 7 && !worldFrame` (ME2 also reports 7 in
  play under some HUD pop-ups; those stay in the world, so the flat panel is the sign), and the rail's Close and a closing tap
  ask for `CloseScreens` then. LE1 never sets it: ME1 unchanged.
- `mainmenu.request` takes `rail` too: opens or closes the rail as a tap does (needs a tracked left controller to stand on).

**ME1's art on ME2.** The rail reads ME1's movies from the player's own cache, `%LOCALAPPDATA%\MEVR\gameart`, which only ME1's
mod writes (`game/GameArt`, LE1 only: ME2 has none of ME1's GFx movies loaded). With the cache there (any ME1 run with MEVR):
`omni-tool rail: the game's art from ...\gameart: fonts yes, tab yes, frame yes`. Without it (a player who never ran ME1 with
MEVR): the rail draws its own look (`assets/menu/omnitool.rcss` without `art`: Titillium/Rajdhani, the drawn frame and tabs,
`mevr-menu-preview`'s `rail-*.png` without `--gameart`), the same entries and behaviour. Game art is never committed or shipped.

ME2 selects the Mission Computer palette automatically. `plugin/RailArt.cpp` maps the cached frame and tabs to warm
shadows, amber edges and gold highlights while preserving their transparency. `assets/menu/omnitool.rcss` contains the
matching text, touch ring and drawn fallback colors under the `mission-computer` theme. ME1 uses its original palette.
Preview the ME2 rail offline with `mevr-menu-preview --le2`. Include `--gameart <folder>` to render the recolored cached art.

### ME2's omni-tool (built, checked 2026-11-14 23:57)

The deviation the owner named ("the model for the Omni tool will be different in Mass Effect 2"). ME2 has no
`BIOG_V_T_Omni_Tool_Z` package. Its omni-tool is the tech powers' crust effect in `SFXGame.pcc` (always loaded), found with
`conversation-scan <ME2 CookedPCConsole> out.txt --game LE2 --class-dump BioVFXTemplate --only SFXGame` (then `--class-dump
Prefab`, `Emitter`, `ParticleSystemComponent` the same way):
- `BioVFX_T_TechPowers._OmniTool.VFX.OmniTool_2Piece_2second`: `bIsCrustEffect`, `fLifeTime` 3, its sound
  `Wwise_VFX_Tech.Play_vfx_techpowers_omni_hand`, prefab `..._OmniTool.Prefabs.OmniTool_2Piece_2Sec_Prefab`;
- its two emitters are ME1's layout: `OmniTool_2Piece_Prefab_Arc1` at `LeftElbowTwist2` (relative (1.08, 2.99, 0.60), the
  gauntlet, `Particles.OmniArm_2sec`, mesh `Meshes.OmniArm`) and `..._Arc0` at `LeftWrist` ((-0.32, -4.75, -0.89), the display,
  `Particles.OmniHand_2sec`);
- `BioVisualEffect.CreateCrustEffect(a_pTemplate, Target, fLifeTime, bUseVFXPool)` is ME1's (`--script
  BioVisualEffect.CreateCrustEffect`).
So `game/OmniTool` runs on ME2 as on ME1 (every handle `ue3::kEveryGame`, LE2 rows in `engine/ReflectCheck`, `runtime::Up()`
instead of `Ready()`), with the template and package per game (`kTemplate`, `kPackage`). Its particle systems complete after
2 s where ME1's loop, so on ME2 `Rewake` starts each again every 1.8 s while it's wanted (log `omni tool: ME2's 2 s particle
systems started again every 1.8 s`). Its brightness power-up finds nothing to drive on ME2 (`power-up through nothing found:
full at once`; its material `OmnitoolMain_Inst` has `OmniOn` and `Intensity` scalars, shared, not effect-owned: [verify]
whether driving them is worth it). **LExSDKv2's LE2 headers are wrong for the particle classes:** `ParticleSystemComponent`'s
`Template`, `SMComponents`, `SMMaterialInterfaces`, `InstanceParameters` and `ParticleSystem.Emitters` 8 bytes early, its
`InstanceParameters` element 48 bytes against the engine's 64; our layer's (the engine's) are right (they read the effect's
particle systems and modules in the game), so those have no LE2 rows (`reflect: 377 of 377 checks agree`).

In the game (fake headset, Freedom's Progress): `omni tool: the game's omni-tool is BioVFXTemplate
BioVFX_T_TechPowers._OmniTool.VFX.OmniTool_2Piece_2second`, `OmniHand_2sec on Shepard's mesh at bone LeftWrist`, `OmniArm_2sec
... LeftElbowTwist2`, `on Shepard's arm`; the snapshot 3 s after the tap shows ME2's orange holographic gauntlet on Shepard's
left forearm, the rail with ME1's art above it.

### Game screens and pointer on the wrist

ME2 uses the shared `WorldUi`, `GamePointer` and `WristBeam` modules. The native GUI draws to the HUD panel while the level
renders in stereo. `MenusLe2` projects the panel's visible crop from the wrist and gives the pointer the whole game window
on the same plane. The left hand holds the screen. The right ray and Shepard's drawn fingertip can interact with it.
The rail takes priority while it owns the pointer. Dismissing the screen discards the old hit target immediately.

The host queues the same logical pointer events for both games. The mod translates them on the game thread before calling
ME2's native `GuiKey`. ME2 uses move 6, left press/release 48/50 and wheel up/down 27/28. The LE2 pad filter consumes the
vertical right stick while it drives the pointer's wheel, so the gesture cannot also switch Scaleform into gamepad mode.
Snapshots report the hit, press and native GUI counters in `gamePointer` and `mod.guiCursor`. The `omniRail.target.tip`
sample lets the existing wrist and rail replay tools aim touch gestures at Shepard's drawn hand.

ME2 asks the Mission Computer to open a page only while it has focus.
When a child page is already open, the mod sends the game's Back event
and waits for the browser. This keeps the outgoing page from receiving
events intended for the newly opened page.

On the wrist, the native child page owns the projection. ME2 can leave one or more Mission Computer movies in the
native stack after opening a page or returning from it. `WorldUi` hides those background movies with
`BioSFPanel.SetMovieVisibility` and keeps them in the stack for native Back. The fake-headset run
`20261115-043419-wrist-visual` captured Mission Computer, Squad and Codex in sequence and verified the underlying menu
stayed out of both child pages. The tagged eye captures show the native omni-tool gauntlet and its projection together.

**Freedom's Progress Save 4, fake headset, 2026-11-15.** The right ray's
trigger activated Squad's Back and returned focus to the Mission
Computer (snapshot `03-42-38-941`). A pose-only replay registered
Shepard's fingertip pressing at `(3708, 2181)` client pixels, 4 mm from
the panel (snapshot `03-54-24-796`). Switching from Squad to Codex
returned to the browser first, then Codex took focus. A trigger click
expanded Council Races. Ten wheel notches moved the Codex from Asari to
Turians, with zero failed GUI calls (snapshots `03-54-55-338` and
`03-55-11-593`). Close returned to gameplay and the pointer target was
cleared (`03-55-22-790`). Both Release hosts built, `mevr-tests` and
`mevr-pad-merge` passed, and the test session restored with zero
differences.

The captures show the Mission Computer artwork behind its active
child page. Physical-headset reach, pointing comfort and readability
still need a pass.

### The game's wheels at the hand (lane AU1, 2026-11-18)

ME1 cuts the game's weapon and power wheels out of the HUD panel onto a quad at the hand (`[Squad] wheelPanel`,
`weaponWheelAt`, `powerWheelAt`; HostServices v12 `setWheelPanel`, which every host served while only LE1's overlays drew it).
LE1's code moved unchanged into `plugin/WheelPanel` (its grid measurement of where the wheel is, `core/vr/WheelCrop`; the
mod's settings; `Place`; the quad; the `[MEVR-WHEEL]` lines word for word); LE1's `HalcyonOverlays.cpp` calls it where the
code was, and `plugin/SequelOverlays.cpp` decides before the HUD panel is drawn (the wheel's band cut out of the panel) and
blits in the panel's `beforeClear`, as the HUD pieces. The wheel up is the game's mode through `engine/GameAdapter.hpp`
(`wheel_panel::WheelOf`: ME1's 2 and 3, ME2's 1 and 2, ME3's 3 and 4). LE1's conversation in the world keeps sharing its
swapchain (`wheel_panel::Swapchain`, `Quad`, `Place`). [verify] on each sequel: the wheel's measured place on their 16:9 HUD
(`[MEVR-WHEEL] measured: ...`; until then `WheelCrop::DefaultCrop`'s guess for a 1280x720 stage), the quad at the left hand
(`-wheel.png`), and the power wheel left on the HUD panel by default (`powerWheelAt`, ME1's). **ME1 unchanged** (the move, the cinema capability, the gates in each game's terms, placement through the dispatcher; sessions `2026-11-18_09-48-02-au1-before2` on main 0f47a370 and `_09-43-42-au1-after2` on 57fe6dc8): at the paused pose `hostView`, the layers and every PNG identical; with the journal on the wrist the world images identical and the HUD panel differing as much as it does between two moments of one run (its own animation); `mevr-menu-preview`'s 91 pictures identical. A first `before` run once submitted 29.26-degree eye views in the journal snapshot, not seen again in three runs of either build. The open wheel's path itself was not exercised (no console route opens the game's wheel on ME1).

### The sequels' own screens (lane AU1, 2026-11-18)

Until now `core/vr/WorldUi`'s tag list knew ME1's GUI library and the sequels' pause-menu pages, so ME2's research terminal,
weapon lockers, stores and minigames, and ME3's stores, terminals and weapon bench, stayed on Halcyon's flat panel (the ME2
and ME3 audits' first finding, docs/knowledge/audits/me2/menus-and-game-screens.md SCR-18). Each game's GUI library, read
offline from its config (Legendary Explorer's `CoalescedConverter` over `ME2\BioGame\CookedPCConsole\Coalesced_INT.bin`'s
`BIOUI.ini` `[Engine.BioSFManager] HandlerLibrary`, 37 templates, and `ME3\BioGame\CookedPCConsole\Coalesced.bin`'s
`BioUI.xml` movie library; the game's own data, kept out of the repository):

| tag | game | handler (movie class) | what it is | our screen |
|---|---|---|---|---|
| `ChoiceGUI` | ME2, ME3 | `BioSFHandler_PCChoiceGUI` | ME2: the research terminal (`SFXGameChoiceGUIData_Research`), the weapon and heavy-weapon lockers (`_Weapons`, `_HeavyWeapons`), the stores, the bonus power (`_HenchmenPowers`) | `ChoiceGUI` (new, the sequels only): in the room toward what was used |
| `MissionCompletion` | ME2, ME3 | `BioSFHandler_PCChoiceGUI` | the mission's completion screen | `ChoiceGUI` (straight ahead: nothing was used) |
| `SkillGameBypass`, `SkillGameDecryption` | ME2 | `BioSkillGame_Bypass_PCHandler`, `BioSkillGame_Decryption_PCHandler` | the bypass and hacking minigames | ME1's `SkillGame`: on the wrist (the omni-tool's own, as ME1's bypass), the whole stage at `wristMenuWidthM` |
| `PartySelect` | ME2, ME3 | `BioSFHandler_PCPartySelection`, `SFXGUI_TeamSelect` | squad selection | ME1's `PartySelect` (already known) |
| `Store` | ME3 | `SFXGUI_PCStore` | the stores | ME1's `Shop`: toward what was used (ME1's vendor rule needs `BioSFHandler_Shop`, which the sequels lack) |
| `WeaponSelect` | ME3 | `SFXGUI_WeaponSelection` | the weapon bench's and the loadout's selection | ME1's `Inventory` (kept on the native panel while it needs the UI world, as ME1's equipment without its figure) |
| `Terminal`, `Mail`, `Elevator` | ME3 | `SFXGUI_Terminal`, `SFXGUI_Mail`, `SFXGUI_Elevator` | the private terminal, its mail, the Normandy's elevator | `Terminal` (new, the sequels only): toward what was used |
| `Accomplishments` | ME3 | `SFXGUI_Accomplishments` | ME3's achievements | ME1's `Achievement` |
| `HintBox`, `QueuedMessageBox` | ME3 | `BioSFHandler_MessageBox`, `_PCMessageBox` | message boxes | ME1's `MessageBox` (stands over its parent) |
| `Personalization` | ME2, ME3 | `SFXSFHandler_PCPersonalization` | the armour locker | ME1's `Inventory` since lane BETA14 (2026-11-28): toward the locker, its Shepard the game's own UI-world render behind it (research/57 section 12); before, Halcyon's panel |

Not ours (left to Halcyon as on ME1): the front end and credits, `PRCStore` (the DLC credits), `Slideshow`, `PhotoMode`,
`NetworkRegistration`, ME3's `Training` and the multiplayer movies.

ME1's measured crops (the shop's x 0.14..0.86, the loot's, the bypass minigame's wrist frame and its 0.30 m width) are ME1's
movies: on ME2 and ME3 every screen shows its whole stage until measured (`DefaultCrop`, `WristCrop`, `WristWidth` per game).
The new screens exist only in the sequels' builds (`#if !defined(MEVR_GAME_LE1)`), so ME1's objects and its `[WorldUi]` lists
are unchanged. ME3's flat panel (the fallback for what is still flat) moved from upstream's 2.2 m and 3.2 m to ME1's 1.4 m
and 2.35 m (`me2_xr.cpp`'s defaults and `me2_menu.cpp`'s ini defaults; a `MELE3VR.ini` that already has `MenuScreenDist` /
`MenuScreenSize` keeps its values). [verify] in the game: each tag's game mode (GUI, 7 on ME2 and 9 on ME3, is assumed),
whether ME2's choice screen sets `bFullScreen` over the UI world, the anchors at a store, the research terminal and a locker
(`world ui: the <screen> screen opened by using ...`), and that ME2's minigames play on the wrist with the ray or fingertip
(their PC handlers take the mouse) and with the stick.


## The checks

**ME2 on the fake headset, 2026-11-14 22:28** (stretch `%LOCALAPPDATA%\MEVR\sessions\20261114-222813-lane-d-menu`; `prep.ps1
-Holder me2-lane-d`, `launch.ps1`, `load.ps1`: Freedom's Progress, Save 4; scripts in a scratch folder, recipe below):
- The baseline: `[MEVR-BASELINE] 7 setting(s) in MELE2VR.ini set to the MEVR baseline: ..., the menu key \ (MenuKey;
  upstream Insert)`. The mod: `reflect: 282 of 282 checks agree` (this lane's rows included).
- `open controls` in `mainmenu.request`: `main menu: opened (the request file)`, `menu: RmlUi 6.3 ready, 1440x900, 4 font
  faces`, `swapchains: main menu 1440x900 made`, `main menu: placed 1.30 m ahead`, the backdrop from the left eye
  (`4096x2304, format 27`); `menu pause: the game paused (the main menu is open; WorldInfo.bPlayersOnly on, as ME2's weapon
  wheel)`. The snapshot's `-mainmenu.png` is ME1's board over a frosted Freedom's Progress; the JSON's `mainMenu` block
  `open: true`. Cost: 0.5-1.2 ms CPU, 0.01-0.05 ms GPU per frame while open.
- A row saved: a replay (`make-menu-recording.py "point 1318 792; click; hold 3"`, `replay.ps1 -Inputs`) clicked Controls >
  Fingers follow yours: `main menu: [Hands] fingers = 0`, and `ASI\LE2MEVR.ini` has `fingers=0` (it had none).
- Game menu (`point 808 47; click`): `main menu: closed (Game menu)`, `menu pause: the game runs again (...
  WorldInfo.bPlayersOnly off ...)`, `main menu: opened the game's pause menu (SFXGameModeDefault.ShowMenu (declared on
  SFXGameModeBase) returned 1; game mode 0)`; the snapshot's flat panel shows ME2's Mission Computer.
- Resume (`point 1296 47; click`) closed it. `restore.ps1`: `verification: 0 differences`.
- Found: the first request line kept PowerShell's CR LF (`section "controls\r\n"`: an empty page): the request file now takes
  its first line only.
- Not by script: the `\` key itself (a scripted key press reaches the game only with its window in front, which a script must
  not force; `OnMenuKey` is LE1's logic) and the both-sticks hold (counts only live controllers).
- Seen in that log, not ours: a first-chance fault in Halcyon ME2's `PcHud::ReadFString` (pchud.cpp:253, under its own SEH)
  at the session's start.

**LE1 unchanged** (2026-11-14 23:07, `tools/fake-headset-session.ps1 -Tag laned-pose -BuildDir build-mono`, lane B's
same-pose script plus our menu opened by the request file; session `2026-11-14_23-06-45-laned-pose`), against lane B3's
"before" run of 23:03 (`2026-11-14_23-03-25-laneb3-before`): the same six layers at the same places (the label 0.2 mm, the
omni-tool target 0.9 mm apart), `hostView` identical (-43.3 / -4.1 / -18.1 uu, 100 uu/m), the HUD panel 0.11% of pixels apart
by more than 32/255. The eyes differ (15% of pixels): B3's build predates main's fc24c20d, which answers LE1's HDR question SDR
by default (its log: `[Colour] hdrDisplay = 0`, the float frame; ours: `answered SDR: the game keeps its 8-bit frame`), so the
two frames are different pipelines, not a change of ours. Then `open comfort` (with PowerShell's CR LF) opened our menu on
LE1 on the Comfort page (`mainMenu.open: true, section: comfort`). The menu's preview: the 91 PNGs pixel-identical (above).
ctest: 53 of 53 in `build` and `build-trilogy`.

**The rail, ME2's omni-tool and Close, 2026-11-14 23:45 to 2026-11-15 00:00** (lane D2; stretches
`20261114-234544-lane-d2-rail` and `-lane-d2-rail2`; Freedom's Progress, Save 4):
1. `python tools\make-wrist-recording.py tap.mevrrec 60 4 0 wrist`, `tools\replay.ps1 -Path tap.mevrrec` (poses only):
   `omni-tool rail: the wrist tapped: open`, `the game's art from ...\gameart: fonts yes, tab yes, frame yes`, `shown on the
   wrist (0.18 x 0.32 m)`, `world ui: the omni-tool's rail is open on foot: Shepard's arm wears the omni-tool`, `omni tool: on
   Shepard's arm`. The snapshot's `omnirail` layer: centre (-0.13, 0, -0.29) m, yaw 24.15 degrees (quaternion (0, 0.209, 0,
   0.978)), 0.18 x 0.32 m: the numbers for step 2.
2. `python tools\make-rail-press-recording.py full.mevrrec 34 "4:tap,12:0.53:0.15,22:0.53:0.84" -0.13 0 -0.29 24.15 0.18 0.32`
   and replay it, snapshots at 3 s, 13 s, 21 s after the tap: the omni-tool on the forearm at 3 s (after one rewake);
   `omni-tool rail: Squad picked: the squad screen asked of the mod`, `omni-tool: opened the squad screen (ME2's pause menu page
   2 ...)` (the snapshot: ME2's squad page on Halcyon's flat panel, the rail at the wrist beside it); then `Close: the game's
   screens close`, the back-out above, `the game's screens are closed (game mode 0)`.
3. `reflect: 377 of 377 checks agree`; `restore.ps1`: `verification: 0 differences` both times.
An earlier press at the rail's centre picked Journal (the centre is Journal's row with the art): the document point matters.

**LE1 after lane D2** (2026-11-15 00:24, `tools/fake-headset-session.ps1 -Tag laned2-pose -BuildDir build-mono`, lane B's
`le1-pose.ps1`: 20 s in the world, `make-walk-recording.py --plan stand:600 --hands view` looped, 8 s, `pause`, two
snapshots 1 s apart; session `2026-11-15_00-24-34-laned2-pose`, snapshot `00-27-11-229`) against lane D's run
(`23-09-26-446`): the same six layers at the same places (the omni-tool target 0.4 mm apart), `hostView` identical, the HUD
panel identical pixel for pixel, the eyes 0.07% / 0.04% of pixels apart by more than 32/255 (what animates between
launches). The menu's preview (one binary, the documents A/B, `--assets`): with this lane's `main.rml` but the guide's
sentence put back, all 91 PNGs pixel-identical with 8e3ab889's document (the Colour group's `le2` attribute changes nothing
on LE1); with the sentence, the seven guide pages change (the owner's wording: "..., or press \ on the keyboard", which
reflows them) and three others by 8-9 pixels (the font atlas gains its glyphs first). ctest: 53 of 53 in `build`; in
`build-trilogy` `mevr-le2-control-client` failed once under load (a game running) and passed alone, the rest passed.

**How to repeat it:** `tools\le2-halcyon-run\prep.ps1 -Holder <you> -BuildDir <worktree>\build-trilogy`, `launch.ps1`,
`load.ps1`; `Set-Content $env:LOCALAPPDATA\MEVR\mainmenu.request 'open controls' -NoNewline`; `python
tools\make-menu-recording.py rec.mevrrec "point 1318 792; click; hold 3"` and `tools\replay.ps1 -Path rec.mevrrec -Inputs`
(document points: `mevr-menu-preview <out> --le2` draws ME2's pages, 1440x900); `tools\snapshot.ps1`; then `launch.ps1
-Stop`, `restore.ps1`.

## What is left

- Check wrist-screen reach, pointer comfort and legibility on a physical headset.
- M4.2's own check: a guided calibration run through on ME2 and its `[Calibration.<key>]` read back by `game/BodyCalibration`
  (built and wired; the fake headset has no interaction profile, so no controller key: `calibration: ... no controller type
  known yet`; a replay of the calibration's poses, or the headset, is next).
- The headset: the menu's legibility and place on ME2, the `\` key and the both-sticks hold (notes/headset-checklist.md).
