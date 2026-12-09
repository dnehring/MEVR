<!-- SPDX-License-Identifier: MIT -->
# Our menu

The player's menu: the glass board in RmlUi, in the host. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Graphics experiments

Use a reversible toggle in **Advanced → Graphics → Experiments** by default for experimental rendering changes. Keep the established behavior as the default, preserve existing settings, and apply changes during the session when the renderer supports it. Settings that affect the same behavior across the trilogy should share one value.

**Cinema UI at screen depth** changes the separate game UI layer on the 3D cinema screen. On puts the UI at the screen plane. Off restores the configured positive `uiForwardM` offset or the stock 0.50 m offset. All three games read `[Cinematics] uiAtScreenDepth` live. Until the player uses the toggle, the existing `uiForwardM` value still applies. Seen on ME1 on the PS VR2 on 2026-12-08: writing the key in a running game moved the UI layer to 0.00 m in front of the screen, then back to 0.50 m, each within 4 s (`plugin/CineScreen`'s log). [Cinema stability research](../../research/122-steamvr-menu-head-turn.md)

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
  texts from the settings: `vr::menu_settings::GuideTexts`; opened once on a first run, `[Menu] controlsShown`), Comfort, Controls
  (its Weapon drawn group: Weapon sight picture Fixed grip / Calibrated, the Gun angle slider and Use my pistol calibration
  since 2026-12-08, every game, docs/systems/weapons.md "The weapon sight picture"),
  Body & calibration (Start calibration opens `plugin/Calibration`), Display, HUD & sights, Advanced
  (Halcyon's settings in sub-tabs). Every row drives a real setting (`plugin/MainMenuSettings`: our
  `LE1MEVR.ini` key by key, Halcyon's live config saved with its own `SaveProfile` when the menu closes;
  never a reset written over a profile; Comfort's turning, vignette and walking rows since 2026-10-23,
  research/31; Display's render resolution is a slider, 50% to 120% of the headset's own eye size in steps of 5 (since
  2026-12-06, the owner: in place of the Headset / × 0.85 / × 0.75 chips and the sequels' 3200 px cap, so Custom can be any
  size; applied once the slider rests, from the next launch; keys `headset`, `headset<percent>`) (Halcyon's
  ladder in Advanced > Performance since 2026-11-06; its Experiments group since 2026-12-06: the right eye's edge
  `[Performance] otherEyeWedge` Off/Forced/Tested, the view shape `oneDrawWindow` Own/Shared, both ME1 only, and the frame
  wait `earlyFrameWait` Auto/Early/Late on every game, each taken live, no mode sets them; research/111 issue 7; the draw
  burst limit since 2026-12-08, ME2 and ME3 only: Off/Standard/Strict over `heldVisibility`, `heldVisibilityFloor` and
  `heldVisibilitySharePct`, each game's own, read back by `held_visibility::MenuChoice`; research/125 sections 7e-7g), and the Upscale row is `[Upscale] method`, since 2026-10-23,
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

## The headset tour's Tour section

- **A developer's tool, invisible otherwise** (2026-12-03, [research/113](../../research/113-headset-tour.md)): while
  `tools/headset-tour.ps1` walks the owner through first-person scenes of the three games in the real headset, the menu has a
  Tour section, first on the rail ("Stop 3 of 12"), and opens on it. It shows the stop (its title, game and kind, what to look
  at, how to start it by hand, whether it is loading, waiting for A or playing) and takes the verdict in one click: Looks right,
  Problem, Play again, Next, End tour. No setting, default or gesture is added; with no tour running nothing of it shows.
- The driver writes `%LOCALAPPDATA%\MEVR\tour\stop.json` (`{id, game, key, kind, title, check, how, state, message, index,
  count, seq, pid, heartbeat}`; `state` loading, press-a, not-started or ready); the host (`plugin/HeadsetTour`, its rules in
  `core/vr/HeadsetTour`, unit-tested) reads it at most once a second, only where the request files are read
  (`dev_channels::Allowed`: `[Debug.LEn] requests = 1`), and shows it while its heartbeat is under 90 s old and the driver's
  process lives. A button writes `tour\answer.json` (`{answer, at, id, report, seq}`) through a temporary file renamed over it,
  and the menu closes; the driver accepts only the answer for the stop and `seq` it showed.
- Problem opens Report a bug with the stop's tag: Send or Save puts `[tour:<id>]` at the start of the report's description and
  answers `problem` with `report: true` (the menu stays open while the report is written; the driver closes it once the report
  is in `reports\inbox`); "Only mark it" answers `problem` without a report. Log `headset tour:`. Ids for scripts
  (`mainmenu.request` `press <id>`): `tour-good`, `tour-problem`, `tour-again`, `tour-skip`, `tour-end`, `tour-mark`,
  `bug-send`, `bug-save`. Offline look: `mevr-menu-preview` writes `section-tour[-loading|-answered].png` and
  `section-report-tour.png`.
