<!-- SPDX-License-Identifier: MIT -->
# Our menu

The player's menu: the glass board in RmlUi, in the host. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## The player's menu is ours

- **The player's menu is ours** (since 2026-10-23, [research/28](../../research/28-main-menu.md)): the approved
  glass board in RmlUi 6.3 (`external/RmlUi`, FreeType in `external/freetype`; static, in the host,
  LE1 only, `MEVR_MAIN_MENU`). Holding both sticks or `\` opens and closes it; Resume or B close it. It's a
  quad fixed in the room where it opens (`[Menu] distanceM`, `widthM`); the game sees no input, the mod no
  controllers, and on foot or in the Mako the mod pauses the game (`[Menu] pause`, HostServices v16,
  `game/MenuPause`: `WorldInfo.PauseGame` like the game's weapon wheel). Buttons and triggers down when it (or the
  calibration) closes are kept from the game until released (`gamepad::CloseLatch` in the XInput hook). Not drawn for over 1 s (the XR session stopped, lost or exiting; the headset
  asleep) it closes by itself and a running calibration is cancelled (`main_menu::OnPresent`, every Present from
  `PerfPresentEnd`), so the desktop game never stays paused with no input. **Its top bar is the way into the game's own
  menus** (since 2026-10-25, research/28 "The game's menus"; no controller menu button can be counted on, e.g. a Quest over
  Link): Game menu (the game's pause menu) closes our menu and asks the mod (HostServices v19,
  `takeGameMenuRequest`; `core/vr/GameMenuRequest`, unit-tested), which, 2 ticks after the menu's pause is lifted, calls the
  game's own function on the game thread (`game/GameMenuRequest`): `ShowMenuGui` (Start's `Console_Menu`) on the ACTIVE
  game mode, looked up on that object's class so the Mako's or a wheel's override runs. **No Holster button on any game since
  2026-11-28** (the owner: "the player would just need to let go, it wouldn't need its own button"; "Holster should come off
  all 3"): a let-go at the holster puts the gun away. The request behind the old button stays for `mevr omni holster` (the
  host's `game_back`; `game/GameMenuRequest`'s Holster: `SFXGameModeDefault.TryHolster` on ME1 and ME2, only while a weapon is
  drawn; ME3's `holsters::PutAway`, `SFXInventoryManager.SetCurrentWeapon(None)` behind `[Holsters] le3PutAway`).
  **Report a bug** (2026-11-29, the owner: in the menu rather than in gameplay) opens the `report` section, where the player
  dictates what happened and saves a report (docs/systems/installer-and-release.md "Report a problem",
  [research/100](../../research/100-in-game-bug-reports.md)). No pad press: the old fake Start
  (2026-10-25) never reached the game (2026-10-26). Logs `main menu request:`, `main menu: opened the game's pause menu
  (<class>.ShowMenuGui returned 1; ...)`, `main menu: holstered the weapon`; snapshots `"mod"."gameMenu"`. **On ME2 and ME3 a
  third entry, Leave** (the owner's answer to question 16, 2026-11-17; research/28 "Leave"): their B tap's `LeaveWorld` (the
  level's `SFXSeqEvt_LeaveWorld` events: an assignment's "return to the Normandy?"), shown only on foot, out of combat and with
  an armed leave event loaded (HostServices v44 `setGameMenuOffers`, fresh 1 s; `mevr omni offers`); never on ME1. The menu button and each hand's interaction profile are only logged (`halcyon bridge:`). Pointer: a controller's aim ray is
  the mouse (trigger clicks, right stick scrolls, haptic ticks); the pad or left stick moves the focus, A
  activates, B backs out then closes. **A clicks the control under the pointer**, else the focused one, and a squeezed
  trigger keeps the pointer still until it moves past `kClickSlopPx` (28 px), so the squeeze's wobble is a click, not a drag
  (2026-11-29, the owner: Resume didn't always register); on Display holding A compares the colour. Sections: Controller guide (every button and gesture,
  texts from the settings: `vr::menu_settings::GuideTexts`; opened once on a first run, `[Menu] controlsShown`), Comfort, Controls,
  Body & calibration (Start calibration opens `plugin/Calibration`), Display, HUD & sights, Advanced
  (Halcyon's settings in sub-tabs). Every row drives a real setting (`plugin/MainMenuSettings`: our
  `LE1MEVR.ini` key by key, Halcyon's live config saved with its own `SaveProfile` when the menu closes;
  never a reset written over a profile; Comfort's turning, vignette and walking rows since 2026-10-23,
  research/31; Display's render resolution offers the headset's own eye size, × 0.85 and × 0.75 of it (Halcyon's
  ladder in Advanced > Performance since 2026-11-06), and the Upscale row is `[Upscale] method`, since 2026-10-23,
  research/28's mapping table; Display's Performance row since 2026-11-06, research/60, docs/systems/performance.md;
  Display's SteamVR-only motion smoothing row asks out-of-process Setup to set the Steam app's override, research/33) or is
  marked Soon. Code: `src/plugin/menu` (game-independent:
  RmlUi's own DX11 renderer wrapped for the game's context, our `chamfer`/`backdrop`/`icon` decorators,
  the data model over `core/vr/MenuSettings`' schema, the frosted backdrop from the left eye's image),
  `src/plugin/MainMenu` (the quad, input, cost). The look is `assets/menu/main.rml` + `main.rcss`
  (deployed to `ASI\menu`, reloaded within a second of a change; `[Menu] assets` can point at the repo).
  Closed it costs nothing. Offline look: `mevr-menu-preview` (PNGs of every section and state, and the
  frame time). Log `main menu:` (its cost every 10 s while open), `menu:`/`rmlui:`; snapshots `"mainMenu"`
  and a `mainmenu` layer.
