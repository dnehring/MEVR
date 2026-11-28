# ME VR Attempt

Native VR mod for Mass Effect Legendary Edition (BioWare's UE3 fork): a C++ ASI plugin loaded by
our own `bink2w64.dll` loader (`src/loader`) or ME3Tweaks' LEBinkProxy, on top of LExSDKv2. One VR system for LE1/LE2/LE3, built LE1 first. Game
mechanics may change to fit VR (see `docs/trilogy-design.md`).

**ME2 continues ME1** (the owner, 2026-11-14): [the continuation plan](docs/le2-continuation-plan.md) (milestones M1-M7:
engine access, the host's services, VRIK fast-tracked, the menus, the cinema screen, the rest, shipping) is ME2's
record (the work list is docs/trilogy-plan.md since 2026-11-16); ME1's systems and defaults on ME2, deviating only where the game forces it. Its lanes run as parallel sessions;
ME2 ships after M5; interrupts on the triggers; the Hammerhead with the Mako's controls and cockpit. **One game run at a
time across sessions:** `tools/le2-halcyon-run/run-lock.ps1` (its `prep.ps1`/`restore.ps1` for ME2 runs on the fake headset).
**One trilogy, one ledger** (the owner, 2026-11-16: unify the approaches; work that ignored ME1's prior art was wasted):
[docs/trilogy-parity-ledger.md](docs/trilogy-parity-ledger.md) rates every ME1 system on ME2 and ME3 (shared, adapted,
forked, missing, n/a; verified or not) with its code and the check that moves it; `tools/parity-ledger.py --write`
regenerates its facts, and ctest `mevr-parity-ledger` fails after a change to a host list, a service, a module's gate or
a seam until they are regenerated and the rows reread. Read a system's row before porting it to a sequel; build it as
the shared core plus a per-game adapter, never as another game-specific copy (a "fork" in the ledger).
**Sequel work starts at [the trilogy plan](docs/trilogy-plan.md)** (2026-11-16): the one work list, keyed by feature
(T01-T53), with the owner's rules gathered once, each feature's shared module, what is left per game, the check that
closes it, who has it, the order, shipping per game and the open owner questions; states and evidence are the ledger's.
The per-game plans named in the paragraphs around this one stay as records and no longer list the work. Take a feature
for every game at once, and update its entry and the ledger in the landing that moves it.

**LE3 port entry point:** [ME3 implementation plan](docs/le3-port-implementation-plan.md),
[current reuse audit](docs/le3-port-reuse-audit.md) and [melee audit](research/le3-melee-audit.md) define the next port.
Keep one shared implementation with three native adapters; audit existing ME1/ME2 systems before adding code.
The plan's implementation ledger tracks foundation work separately from native acceptance. First-person world conversations are
release scope on ME2 and ME3 since 2026-11-19 (the owner changed priorities; one module, `game/SequelConversationWorld`, on ME1's
rules; experimental and off by default, the 3D cinema screen the default: docs/trilogy-plan.md T49);
authored seated scenes (such as shuttles) must reject traversal while retaining head tracking.
**In first person, Shepard's authored animation never plays on the body the player sees and is** (the owner's general rule,
2026-11-20: the player's tracked body is what his body does; where the game depends on an animation, keep its logic, not its
motion). [research/76](research/76-no-authored-shepard.md) is the audit of where it still plays and the plan (T55); scripted
hand actions become the player's through scene actions (research/75, T54).

## Git

- **Commit freely.** The user gave standing permission (2026-10-07) to commit without asking.
  Commit at natural checkpoints (milestones, verified changes).
- **Public repository:** `origin` is https://github.com/dnehring/MEVR (public since 2026-10-23). **The user
  pushes**; prepare a push by checking what `origin/main..main` adds: commit emails only the no-reply address
  (`17148851+dnehring@users.noreply.github.com`, set in this repo's config), no game data, dumps, recordings,
  snapshots or binaries, no personal paths, no decompiled or near-whole reconstructed game code in notes, every
  file with its SPDX line (`tools/check-spdx.py`). Push only `main`: never the local `backup/pre-rewrite-main`
  or `worktree-agent-*` branches. `notes/publication-audit.md` stays local.

## Licensing rules (GPL-3.0 project since 2026-10-08)

- The project as a whole is GPL-3.0 (`LICENSE`, `NOTICE.md`); our original files are MIT
  (`LICENSES/MIT.txt`, README "Licensing"). Code from GPL-3.0-compatible sources may be
  copied and modified: GPL-3.0 (Halcyon's MassEffect1/2/3-VR, Overlord, h2-mod, Legendary
  Explorer) and permissive (REFramework, vrframework, MinHook, ImGui). Keep their copyright and
  license notices, and list them in `NOTICE.md`. GPL-2.0-only code is **not** compatible.
- **SPDX line on every new file** (first line, its comment syntax): `SPDX-License-Identifier: MIT`
  for our own code, `GPL-3.0-only` for anything in `src/halcyon/` or containing code adapted from a
  GPL source (and then list it in `NOTICE.md`). Copying GPL code into an MIT file makes it GPL: change
  its line. `python tools/check-spdx.py` lists files without one (`--add MIT <files>` adds it).
- Halcyon's code lives in `src/halcyon/`: imported verbatim in its own commit, then modified, so
  `git log` shows exactly what we changed.
- Closed binaries (e.g. the ME2VR download): never disassemble, decompile or run them. Their
  READMEs, configs and log strings are fair game for concepts.
- UEVR and TF2VR are all rights reserved: never clone or copy.
- LExASIs and LEBinkProxy have no license: read for patterns; ask ME3Tweaks before copying.
- LExSDKv2: use as a git submodule only, never vendored into `src/`.

## Renderer (LE1): Halcyon's, inside our host

- **Direction (user, 2026-10-08): our work is VRIK** (controller aim, arm IK, the gun in the hand,
  two-handed grip, the reticle along the gun). Halcyon's experience is the core: touch it as little
  as possible, only to fix its bugs (like the HDR blue screen) or where VRIK needs a seam. Before
  changing one of its settings or behaviours, compare with upstream (`reference/MassEffect1-VR/
  release/`, `vr_config.h` defaults). **No head aim:** the deploy writes `combatHeadAim = 0` and
  `makoHeadAim = 0`; the hand aims, the head drives the view only (one exception, ours, not Halcyon's: the Mako's turret
  riding in the cockpit, below).
- Since 2026-10-08 LE1's VR renderer is Halcyon's (`src/halcyon/le1`, built as the `halcyon-le1`
  static library and linked into the **host** ASI, so it isn't hot-reloaded). It owns OpenXR,
  Present, stereo (two renders per present), first person (K), head look and its ImGui menu.
  Its log is `%LOCALAPPDATA%\MELEVR\MELEVR_Log.txt`; its settings are `MELEVR.ini` in
  `Binaries\Win64\ASI`. Its keys: R recenter (or double-click the right stick), K first person; its
  `menuKey` (`220`, `\`, in our deploy; upstream Insert) now opens **our** menu (below), and Ctrl or
  Shift + `\` its own. Our own VR hotkeys are off on LE1. All of its key polls (menu key, R, K, P, profile keys)
  count only with a window of the game in front (`[MEVR]` seam `MevrBridge::KeyDown`; a `\` typed in Discord
  opened our menu). The menu names keys by the layout (`GetKeyNameText`: `\` is `^` on a German keyboard).
  Its `MELEVR.ini` save (`vr_config.cpp WriteIniFromSlots`, `[MEVR]`) writes a `.tmp` and moves it over the file,
  and is refused for the session if the file existed but couldn't be read at launch (it would put code defaults
  over all four profiles).
  Recenter is yaw-only as upstream, except that a recenter the player asks for also removes a badly
  tilted base space (rolled past 90 degrees, or tilted past `recenterTiltDeg` for 1.5 s: SteamVR's
  upside-down start; [MEVR] `RecenterOrientation`, `core/vr/Recenter`, log `[MEVR-RECENTER]`).
- **The player's menu is ours** (since 2026-10-23, [research/28](research/28-main-menu.md)): the approved
  glass board in RmlUi 6.3 (`external/RmlUi`, FreeType in `external/freetype`; static, in the host,
  LE1 only, `MEVR_MAIN_MENU`). Holding both sticks or `\` opens and closes it; Resume or B close it. It's a
  quad fixed in the room where it opens (`[Menu] distanceM`, `widthM`); the game sees no input, the mod no
  controllers, and on foot or in the Mako the mod pauses the game (`[Menu] pause`, HostServices v16,
  `game/MenuPause`: `WorldInfo.PauseGame` like the game's weapon wheel). Buttons and triggers down when it (or the
  calibration) closes are kept from the game until released (`gamepad::CloseLatch` in the XInput hook). Not drawn for over 1 s (the XR session stopped, lost or exiting; the headset
  asleep) it closes by itself and a running calibration is cancelled (`main_menu::OnPresent`, every Present from
  `PerfPresentEnd`), so the desktop game never stays paused with no input. **Its top bar is the way into the game's own
  menus** (since 2026-10-25, research/28 "The game's menus"; no controller menu button can be counted on, e.g. a Quest over
  Link): Game menu (the game's pause menu) and Holster close our menu and ask the mod (HostServices v19,
  `takeGameMenuRequest`; `core/vr/GameMenuRequest`, unit-tested), which, 2 ticks after the menu's pause is lifted, calls the
  game's own function on the game thread (`game/GameMenuRequest`): `ShowMenuGui` (Start's `Console_Menu`) on the ACTIVE
  game mode, looked up on that object's class so the Mako's or a wheel's override runs; `SFXGameModeDefault.TryHolster`
  (Back's `Console_Holster`) on foot, only while a weapon is drawn (it's a toggle). No pad press: the old fake Start
  (2026-10-25) never reached the game (2026-10-26). Logs `main menu request:`, `main menu: opened the game's pause menu
  (<class>.ShowMenuGui returned 1; ...)`, `main menu: holstered the weapon`; snapshots `"mod"."gameMenu"`. **On ME2 and ME3 a
  third entry, Leave** (the owner's answer to question 16, 2026-11-17; research/28 "Leave"): their B tap's `LeaveWorld` (the
  level's `SFXSeqEvt_LeaveWorld` events: an assignment's "return to the Normandy?"), shown only on foot, out of combat and with
  an armed leave event loaded (HostServices v44 `setGameMenuOffers`, fresh 1 s; `mevr omni offers`); never on ME1. The menu button and each hand's interaction profile are only logged (`halcyon bridge:`). Pointer: a controller's aim ray is
  the mouse (trigger clicks, right stick scrolls, haptic ticks); the pad or left stick moves the focus, A
  activates, B backs out then closes; on Display holding A compares the colour. Sections: Controller guide (every button and gesture,
  texts from the settings: `vr::menu_settings::GuideTexts`; opened once on a first run, `[Menu] controlsShown`), Comfort, Controls,
  Body & calibration (Start calibration opens `plugin/Calibration`), Display, HUD & sights, Advanced
  (Halcyon's settings in sub-tabs). Every row drives a real setting (`plugin/MainMenuSettings`: our
  `LE1MEVR.ini` key by key, Halcyon's live config saved with its own `SaveProfile` when the menu closes;
  never a reset written over a profile; Comfort's turning, vignette and walking rows since 2026-10-23,
  research/31; Display's render resolution offers the headset's own eye size, × 0.85 and × 0.75 of it (Halcyon's
  ladder in Advanced > Performance since 2026-11-06), and the Upscale row is `[Upscale] method`, since 2026-10-23,
  research/28's mapping table; Display's Performance row since 2026-11-06, research/60, below;
  Display's SteamVR-only motion smoothing row asks out-of-process Setup to set the Steam app's override, research/33) or is
  marked Soon. Code: `src/plugin/menu` (game-independent:
  RmlUi's own DX11 renderer wrapped for the game's context, our `chamfer`/`backdrop`/`icon` decorators,
  the data model over `core/vr/MenuSettings`' schema, the frosted backdrop from the left eye's image),
  `src/plugin/MainMenu` (the quad, input, cost). The look is `assets/menu/main.rml` + `main.rcss`
  (deployed to `ASI\menu`, reloaded within a second of a change; `[Menu] assets` can point at the repo).
  Closed it costs nothing. Offline look: `mevr-menu-preview` (PNGs of every section and state, and the
  frame time). Log `main menu:` (its cost every 10 s while open), `menu:`/`rmlui:`; snapshots `"mainMenu"`
  and a `mainmenu` layer.
- **One supported renderer configuration** (2026-11-09, the owner: players get the life-size first-person experience only):
  `MevrBridge::ModernBaseline` (`[MEVR]` seam after `LoadFromIni` and `LoadProfile`; also the menu's Reset) pins Stereo 2
  (no mono, AER, DIBR or old SBS), `sfr2Metric`, `sfr2MetricEyeFrustum`, `sfr2MetricDepth = 1`, `questFovMatch`, `vrFovFillEnabled`,
  `leanEnabled`, `lookSensitivity = 1`, `menuFlat`, `galaxyFlat`, `fpEnabled`, `fpHideHead`, no head aim, `decoupledPitch`,
  no depth-pop key, whatever MELEVR.ini says (log `halcyon bridge: the MEVR baseline`); a changed mode rewrites the game's
  render size for the next launch. Our menu's Advanced has no rows for them (tabs Tracking, Performance, Graphics, Game UI,
  Profiles, Diagnostics). Only the classic menu can still change them live, for that session.
- **Halcyon's own menu** is the developer fallback: Ctrl or Shift + `\` (no longer a row in our menu since 2026-11-09;
  both thumbsticks held no longer open it). It takes the pad (Touch merged in as
  Xbox pad 0: left stick/d-pad, A, B; upstream never set ImGui's `HasGamepad` backend flag, so pad nav
  was dead until we did) and our laser pointer (`src/plugin/MevrMenuPointer.cpp`: a controller's aim ray
  on the menu quad, world-locked by default (`worldLockedPanels`, `src/plugin/WorldPanels.cpp`), is the
  mouse, trigger clicks, right stick scrolls). Our tab there, "VR hands" (`src/plugin/MevrMenuTab.cpp`),
  edits `[Hands]` and `[Squad] wheelStick` in our settings file (the mod re-reads it) and writes the arm-length
  sample (`[Arms] measureRequest` counter plus grip/head positions; `armLengthM` is shown if present).
- **Per-eye depth for runtime reprojection** (lane DEP1, 2026-11-21, [research/78](research/78-depth-layer.md); a spike, off
  by default: `[Stereo] submitDepth = 1`, file-only): with sharePass 5 each eye's scene depth is copied out of its render
  (`DrawReplay`'s depth-clear tap, `RenderLevers`' eye-render tap), resampled onto the colour's grid into one depth swapchain
  and chained as `XrCompositionLayerDepthInfoKHR` on the world layer's views, the range read off the engine's projection each
  frame (`core/vr/DepthLayer`, `plugin/DepthLayer`, `[MEVR]` seams in xr_session.cpp); only plain on-foot Stereo 2 frames.
  Logs `depth layer:`; snapshots `"depthLayer"`, `<stamp>-left-depth.png` and the alignment in `snapshots\depth\`. Both eyes
  aligned (0, 0) on the fake headset (research/78 runs 5-6). **ME2 too** (lane DEP4, 2026-11-21, [research/80](research/80-depth-layer-sequels.md)
  section 11; built, not run): `plugin/DepthLayer` is the shared module, each game's capture behind `plugin/DepthCapture.hpp`
  (`DepthCaptureLe1`, `DepthCaptureSequel`: RenderLevers' depth taps on every eye render, the clear seam and the left-eye
  snapshot's pair latch), the seams `MevrSeams::DepthLayer*`; `[Stereo.LE2] submitDepth = 1`, a run `prep.ps1 -SubmitDepth`.
  **ME3 on the same capture** (lane DEP5, research/80 section 13; built, not run): le3's tree calls the four seams (`[MEVR]
  research/80`), `[Stereo.LE3] submitDepth = 1`, a run `prep.ps1 -Game LE3 -RendererPreview -SubmitDepth`.
- **One seam vocabulary for the three renderers** (2026-11-16, research/trilogy-seams.md): a seam more than one renderer
  has is `MevrSeams::X` in `src/halcyon/MevrSeams.h` (one signature; implemented once in `plugin/Seams.cpp` where every game
  answers alike, else in that game's bridge); each tree's `mevr_bridge.h` holds only its own. A shared host module asks
  `renderer::Capabilities()` (`plugin/Renderer.hpp`) instead of `#if MEVR_WITH_HALCYON_LEx`.
- Our seams into it are marked `[MEVR]`; LE1's own are declared in `src/halcyon/le1/mevr_bridge.h`
  (implemented in `src/plugin/HalcyonBridge.cpp`): static OpenXR loader, our controller actions
  on its session, Touch → Xbox pad 0 in its XInput hooks. Keep changes to its files small and
  marked; `git log -p -- src/halcyon` must show every change.
- The mod learns from `HostServices::controllers` that the host owns VR, and then skips our own
  VR output (`core/vr/Output`), scene view hook, reflection fix, XInput hook and VR hotkeys.
- **UObject::ProcessEvent is hooked by the host at attach and never removed** (all games); the
  mod's handlers run through `HostServices::setProcessEventCallback`. Halcyon hooks it too, with
  its own MinHook, on top of ours: never uninstall a hook another hooker may sit on.
  **LE3's candidate host now integrates Halcyon's ME3 renderer** (`src/halcyon/le3`, `MEVR_WITH_HALCYON_LE3`;
  [foundation and remaining gates](research/le3-renderer-integration.md)). It reuses controller/floor/pad/test-loop services;
  native reflection now passes the protected 259-row probe and ordinary Normandy save loading/reloading is verified.
  Body/UI outcomes and VR acceptance remain pending. ME3's renderer pins ME2's baseline after every ini load (`[MEVR]`
  `ApplyMevrBaseline` in le3 me2_menu.cpp since 2026-11-17: first person with the head hidden, no head aim, no stick pitch,
  flat menus, cinematic conversations, no profile hotkeys or R recenter, `\`; K still toggles first person). Its
  conversations and cutscenes go on ME1's 3D cinema screen by default, every corroborated cinematic whatever its mode, and
  our menu offers it (`renderer::Caps::cineScreen`, 2026-11-18, the owner: the default as on ME1 and ME2).
  ME3's life-size stereo renders each eye through its own frustum (mode 2, as ME1 and ME2; the owner's answer to
  docs/trilogy-plan.md question 17, 2026-11-17): `MELE3VR.ini [VR] MetricEyeFrustum` (LE1's `sfr2MetricEyeFrustum`), 1 by
  default (0: the shared symmetric window, mode 1), not pinned by the baseline, with the host's flare fix on by default
  (`plugin/FlareWindow`, `ASI\LE3MEVR.ini [Stereo] flareWindow`: ME3's lens-flare reflections unprojected through the CPU's
  own window, else every lamp's flare lands off its lamp, differently per eye; research/le3-flares-and-window.md). **The
  sequels' render size follows the headset as ME1's** (the owner, 2026-11-18; research/le3-flares-and-window.md section 6):
  at the first VR start `FirstStartEyeSize` writes 0.85 of the recommended eye (ME3: sides in multiples of 8; ME2: at least
  16:9, its HUD isn't drawn on a near-square frame, and at 4:3 the power wheel at the hand cuts out the wrong band for 5% less
  GPU: kept at 16:9, section 6.1) into `MELE2VR.ini`/`MELE3VR.ini [VR] RenderW/RenderH` and GamerSettings
  for the next launch, once (`[Display] eyeSizeSet`; `core/vr/RenderTarget`, `renderer::SetRenderTarget`); the runner pins
  it (`prep.ps1 -FirstVrStart` runs it on ME2). ME3's shipped stand-in is 3072x2216 (the code default when the keys are
  missing), ME2's 4096x2304;
  `tools/deploy-asi.ps1 -Game LE3` installs `src/halcyon/le3/runtime/MELE3VR.ini` (the runner's preview without diagnostics)
  when there is none, `vr-game-settings.ps1 -Game LE3` writes its size. `[Stereo] windowEyes` stays 0 until a HUD check.
  Use the existing protected desktop/engine-request routes in
  `tools/le2-halcyon-run/README.md` for discovery; do not deploy the candidate as accepted VR support. The chapter
  save tested as a combat candidate enters cinematic/injured modes and is not an accepted ordinary combat fixture.
  **LE2's host runs Halcyon's ME2 renderer**
  since 2026-11-14 (`src/halcyon/le2`, library `halcyon-le2`, `MEVR_WITH_HALCYON_LE2`, not the diagnostic host; started by
  `plugin/HalcyonLe2`, seams in `src/halcyon/le2/mevr_bridge.h` implemented in `plugin/HalcyonLe2Bridge.cpp`: static loader,
  our actions on its session, Touch as pad 0, its Present-thread ProcessEvents queued for the game thread; its log
  `MELE2VR_Log.txt`, its settings `MELE2VR.ini` next to `MassEffect2.exe`; run once on the fake headset 2026-11-14:
  stereo and the queue work, first person is off until that ini has `[FirstPerson] Enabled=1` (K toggles it), the eyes
  take the monitor's shape; research/le2-renderer-integration.md "The first run on the fake headset"). **ME1's choices on
  ME2's keys:** `[MEVR]` `ApplyMevrBaseline` in `me2_menu.cpp` after every ini load (stereo, flat menus, no profile
  hotkeys, no recenter on R, ME2's reload, first person, no head aim (nor in the Hammerhead: `VehicleHeadMode 1`, free look), no stick pitch, upstream's first-person conversations off; conversations and cutscenes
  on ME1's 3D cinema screen, `plugin/SequelCinema`), its hotkeys only with the game in front
  (`MevrBridge::HotkeyDown`). **ME2 continues ME1** (the owner, 2026-11-14): ME1's systems and defaults, deviating only
  where ME2 forces it; the order (the host's services, then VRIK fast-tracked, then menus, then the cinema screen) is
  docs/le2-from-le1.md sections 0 and 4;
  the deploy installs upstream's `MELE2VR.ini` (4096x2304 until the first VR start sizes it from the headset, above; the
  flat panel at ME1's 1.4 m / 2.35 m) with `vr-game-settings.ps1 -Game LE2`'s borderless window.
  **On LE2 `game/SystemSettings` waits until a level has been in gameplay for 3 s**: a `scale set` during the load with the
  game's depth of field on faulted the rendering thread in the first gameplay frame, the game hung (9 of 9 runs;
  "Defaults from ME1" there, gotchas/me2-scale-set-during-load).
  **ME2's vault** (lane E, research/le2-traversal.md; `game/Traversal`, rules `core/vr/Traversal`, host `plugin/TraversalCue`,
  HostServices v40 `setTraversal`; `[Traversal]` in `ASI\LE2MEVR.ini`): no cover snap in VR, so a double A standing at an
  obstacle the game can vault (within 0.39 m of the slot, facing within 45 degrees) calls ME2's own `MantleCover`
  after its own `CanPerformMantle` admitted it with `m_bCanMantleOutsideOfCover` and the stick's push set for that one call
  (journalled, put back in a `__finally`); since 2026-11-18 (a barrier Freedom's Progress requires couldn't be crossed,
  research/le2-traversal.md "The vault Freedom's Progress requires") also with the head's facing for the call and the pawn turned
  to the slot at the commit (`facing = head`), and with the weapon away as if drawn (`holstered = 1`; nothing drawn). **The step
  to the vault** (the owner's "C", 2026-11-19; research/le2-traversal.md "The step to the vault"; `vr::traversal::StepWalk`): a
  double A within `stepReachM` (1.5 m) of a slot from the view, the head within `stepFacingDeg` (60) of its direction, where the game
  doesn't admit it yet, walks Shepard there with the game's own walk (the mod's stick written into `BioPlayerInput.PlayerInput`'s
  result), asks `CanPerformMantle` each 0.05 s with the slot's facing and vaults at the first yes (the owner's barrier: admitted at
  the pawn 0.32-0.36 m, the view 0.27 m); the player's stick past 0.3, 1 s without getting nearer or 4 s end it; comfort's vignette
  counts it as walking; `stepTo = 0` off. **The cue is on by default** (`cue = 1`): it shows exactly where a double A would act
  (logged with why at each change). ME2's camera stays level and smooth through it; `view = level` and `mask = vignette | blink`
  are options, off by default. Fixture: Save 4's spaceport, `tools/le2-halcyon-run/vault.ps1`; the owner's barrier
  (`CoverLink_5` slot 1) through `smoke-owner-save.ps1`'s barrier phase and `mevr traversal place CoverLink_5 1 1.2`;
  `mevr traversal slots | near | place | go | pause | trace ...`; logs `traversal:`, `traversal cue:`.
  **Arm IK across root-motion steps** (every game; `core/ik/GoalStep`, `engine/BonePose` `GoalFrame`, research/le2-vrik.md):
  the vault's pose moves the `Camera` bone up to 113 units in the mesh's space before the actor steps, and goals left in
  that space rode the step (hands 0.7-1.0 m off for a frame); the writer solves in the goals' frame whenever the bone moved
  past 1 unit since the goals were computed and the view hangs on it (not a held view). `mevr armik step [off|camera] [units]`.
  **The goals in the frame the mesh is drawn in** (every game, research/84, gotchas/goals-drawn-in-the-next-frames-mesh): the
  pose update writes them before the game turns the actor, whose turn the view doesn't share, so each tick of the pawn's turn drew
  the hands 0.68 cm a degree off (the owner's "stutter" while walking); `ik::GoalsInNextFrame` repeats the last tick (the mesh's
  turn, the view's place and turn, `ik::NextTickShare`, `ik::NextYawTurn` from the `DesiredRotation`). `mevr armik next on|off`;
  `mevr armik trace <s> [label]` (game/HandsTrace: each drawn wrist against its goal and controller, per tick) with
  `tools/le2-halcyon-run/hands.ps1` (replayed walks with the hands swept, `make-walk-recording.py --sweep`) and `tools/hands-audit.py`.
  **The forearm turns with the hand** (every game, research/14 "The forearm's twist", gotchas/rigid-forearm-candy-wrapper; the
  owner's candy-wrapper wrist palms up, 2026-11-26): `ik::PoseArm` carries the forearm's subtree rigidly but turns
  `<Side>ElbowTwist1/2` about the forearm by 0.45 and 0.9 of the roll the controller's hand adds (`core/ik/ForearmTwist`, the roll
  by swing-twist of the hand's change on its forearm, continuous to 209 degrees); `[Hands] forearmTwist`, `mevr armik twist on|off|auto`, the hands
  trace's `Twist*` columns, `tools/wrist-audit.py`, `tools/le2-halcyon-run/wrist.ps1`.
  **On an HDR display (this machine's) ME2's swap chain is R16G16B16A16_FLOAT in gameplay**, whatever `DesiredRange` says;
  Halcyon's ME2 renderer assumes 8 bits (its eye copies did nothing: black or stale eyes; no SFR left eye, no UI treatment):
  `plugin/EyeCopy` draws such a frame into the eyes, and `[Colour] hdrDisplay = -1` in `ASI\LE2MEVR.ini` answers the game's
  `IDXGIOutput6::GetDesc1` SDR so it stays 8-bit (LE2's default, an interim stop gap the owner approved 2026-11-14 until
  native HDR works, research/le2-hdr.md; ME1 answers SDR by default too since the same evening; research "The black eyes",
  gotchas/me2-float-swap-chain). ME2 snapshots also save each eye's source and the eye right after the copy. Our quads
  reach ME2's frame through `MevrBridge::OverlayLayers` (me2_xr.cpp before xrEndFrame; the vignette, the HUD panel and the
  hand reticle, with `plugin/Swapchains` in both hosts). **ME2's UI is on our body-locked HUD panel** (2026-11-14,
  research "Step 4"): `[MEVR]` `MevrHudPanelDraw` in d3d_capture.cpp's three draw hooks sends each SFR UI draw to
  `plugin/HudPanel` (the panel's core, shared with LE1's HalcyonOverlays; the reticle is `plugin/HandReticle`); ME2 draws
  the HUD twice a frame (once per Draw), both batches go to the panel, the later replacing the earlier; PcHud's per-element
  moves stand down while it does (`PcHud::SetAuthoredLayout`). What's left of M2: research "What is left of M2".
- **Never call ProcessEvent (or anything that runs UnrealScript) off the game thread** (the engine tick's).
  The script VM keeps its state in process-wide globals (GPropAddr, GRuntimeUCFlags...), so a call from the
  Present/render thread races the game thread's script. That caused the 2026-10-23 crash (Halcyon's
  Present-thread hides; [research/36](research/36-crash-breadcrumbs.md)). Halcyon's `ProcessEventSEH`
  (head_aim.cpp, game_camera.cpp) queues off-thread calls for the next tick (`[MEVR]` seam,
  `MevrBridge::QueueProcessEvent`, `plugin/GameThreadCalls`). The host hook logs any other call as
  `process event: off the game thread: <fn>`.
- **Crash breadcrumbs** (research/36, HostServices v18): the host keeps the last 128 ProcessEvents, the mod's
  CallFunction handlers and the mod's writes into engine memory. Every new write into engine memory gets a
  `write_journal::Wrote("Module.what", address, size)` right after it (`core/WriteJournal.hpp`).

## How we work

`docs/development-approach.md`: build on Halcyon and own the VRIK; let Claude see the game through
the test loop (eye snapshots, pose recording and replay); read the engine with Ghidra
(`tools/ghidra`, GhidraMCP) instead of by hand; parallel agents in worktrees (at most two at a time), merged only after
`build-trilogy` (it contains the LE1-only `build`) and `build-mono` build and the tests pass; inside a game run, iterate by hot
reload rather than relaunching, and show ME1 unchanged by its compiled code before running a same-pose pair (the owner,
2026-11-17: the process was much too slow).

**The agents' workflow tools** (2026-11-27, [research/93](research/93-agent-workflow.md), the skill `agent-workflow`; seven weeks of
transcripts measured): `tools/mevr-status.ps1 [-Has <commit>]` (the game, its world, each game's installed build and whether a
commit is in it, locks, crash files: one call, exit 0), `tools/mevr-log.ps1 -Game LEn [-Tag x] [-Errors]` (what the logs said
since your last look), `tools/build.ps1 -Tree <tree> [-Check] [-Test]` (one build per tree, a `RESULT` line, the real exit code;
never pipe a build through grep), `tools/worktree-init.ps1` (a fresh worktree's submodules: never copy them),
`run-lock.ps1 -Take -Wait` in the background. Wait for background work by its notification, never sleep-and-poll; edit with
Edit, not scripts. **Hooks** (`.claude/settings.json`, `tools/hooks/guard.py`, rows in `tools/hooks/rules.json`, ctest
`mevr-hook-guard`) refuse the commands that kept failing and add the known fix to familiar failures; when a gotcha bites again,
add its row.

## Before each VR milestone

Read the matching chapter of `reference/vrframework/guides/` (MIT, a 17-part guide on adding
VR to closed engines): 07 frame timing, 08 stereo, 09 camera math, 10 submission and TAA,
11 HUD, 12 input, 14 engine quirks. Don't re-derive what it already explains.
`research/12-vr-frameworks-survey.md` explains why we keep our own small core rather than
switching frameworks.

## Layout and workflow

- `research/`: sourced findings. Record new findings here with sources. Mark unverified UE3
  assumptions **[verify]** and update the hypothesis table in `research/08-ue3-hypotheses.md` as
  they're confirmed or refuted.
- `docs/`: plans and decisions. Keep them consistent with `research/`.
- `docs/knowledge/`: the knowledge bundle ([Open Knowledge Format](https://okf.md/spec/): markdown with YAML
  frontmatter, `type` the only required key). `gotchas/` holds every problem that bit twice or cost hours: the symptom
  in every wording it had, the cause, the fastest check, the fix in place, the dates it bit (`bitten`). **When a
  symptom sounds familiar, read `docs/knowledge/gotchas/index.md` before investigating; when one bites again, add the
  date and the new wording there.** New ones follow `docs/knowledge/how-to-write.md`; `python tools/check-okf.py
  docs/knowledge` (ctest `mevr-okf`) checks the bundle.
- `reference/`: read-only third-party clones (gitignored). Recreate with `tools/fetch-references.ps1`.
- `tools/motion/`: our generated animation (since 2026-11-19, the owner: author and maintain the flow): NVIDIA ARDY text-to-motion
  from the owner's game-asset-pipeline (`I:\game-asset-pipeline`, WSL2) retargeted onto ME skeletons, `ardy-clip.py generate |
  skeleton | retarget | metrics | self-test` (README there: the flow, the `mevr-clip` format, licences). Any change to the flow
  goes into its README and self-test; skeleton TSVs are game data and stay local.
- `tools/rig/`: re-rigged characters (since 2026-11-19, the foundation for hair and soft tissue on any character): `mevr-rig`
  adds hair chains (generated from the hair mesh) and soft-tissue bones to a character's meshes from the player's own game
  files, into a package of ours (materials as imports), per a plan in `tools/rig/plans/` (ME3 Miranda: `le3-miranda.jsonc`);
  `install.ps1` for development installs; the mod wears them through `engine/GameAdapter.hpp` `kHairStandIns` and drives
  the bones in `engine/HairPose` (README there: the flow, what the tool edits, placing regions). Built packages are game data.
- `tools/qa-combos/`: QA combinations on every game without a hand-made save (since 2026-11-23, T61, research/88, the owner: "many
  combinations for all games to properly QA"): a spec per combination (class, powers and ranks, ME3's evolutions, the equipped
  power, weapons, squad, level, place, console lines, `probe: cast`), `combo.py plan|save|console|check|matrix` (the sequels' class
  and powers by the save: `le2-save.py`'s encoder, shared by `le3-save.py`, re-encodes byte for byte; ME1's powers by its bonus-talent
  cheats; each says what it couldn't set), `run.ps1` steps through specs or a matrix in the running game (`load.ps1` of the written
  `Save_09NN`, the grants, the wheel's equip, `mevr qa status` checked, the cast through `powers.ps1 -OnlyPower`), `classes.json`
  generated from the power census (`classes.py`). `mevr qa status|place|power|rank` (`game/QaCombo`): ME2's power classes load with
  their class package (`SFXEngine.LoadSeekFreeObject("SFXGamePawns.SFXCharacterClass_<Class>")`, BIOEngine.ini's DynamicLoadMapping).
  ctest `mevr-qa-combos`; the skill `qa-combinations`. Generated saves are game data: in the career folder for the run, moved aside by restore.
- `notes/headset-checklist.md`: everything that still needs the user in the headset, by area and owning session, plus
  what Claude can check alone on the fake headset. Add a line when you build something that needs the headset; delete it
  (and write the result in its research note) once it's checked.
- `notes/game-inventory.md`: exe versions and hashes from `tools/inventory-game.ps1`. Re-run after
  game updates. All three exes are 2.0.0.48602 (the build LExSDKv2's RVAs target).
- `mods/`: raw mod downloads (gitignored). Unpack `.m3m` merge mods with `tools/extract-m3m.ps1`.
  MassFPS by Aphar (Nexus mod 1731, fully permissive) was studied locally
  ([research/11](research/11-massfps.md)); its files aren't in the repository: download it from Nexus
  and extract it with `tools/extract-m3m.ps1` to read them.
- Game install: Steam app 1328670, currently `C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition`.
- Dev machine: RTX 4090, Quest via the Oculus OpenXR runtime, VS 2022 Build Tools (no IDE), CMake.

## Build

- Configure: `cmake -S . -B build -G "Visual Studio 17 2022" -A x64`. Build:
  `cmake --build build --config Release --target MEVR-LE1`, producing `build/Release/LE1MEVR.asi`.
- **Cold builds** (lane BLD, 2026-11-17): every project compiles its sources in parallel (MSBuild's multi-tool task,
  `CMAKE_VS_GLOBALS` at the top of `CMakeLists.txt`; before, each project's files went through one cl.exe in turn), and
  the third-party libraries (LExSDKv2's SDKs, the OpenXR loader, FreeType, RmlUi) come from a prebuilt cache in
  `%LOCALAPPDATA%\MEVR\build-cache` (`tools/cmake/ThirdParty.cmake`: keyed by the submodules' commits, never with local
  changes, the compiler, Windows SDK, flags and those settings; a configure without an entry builds it once, about a
  minute, under a lock; Release only: `-DMEVR_THIRDPARTY_CACHE=OFF`, and CI, build them from source; a submodule folder that
  isn't its own checkout builds from source, and entries unused for 3 days are deleted: until 2026-11-23 such a folder keyed
  on the superproject's commit and the cache grew 0.9 GB per commit, gotchas/run-data-fills-the-disk). The binaries are
  the same (sizes, sections, exports compared). A fresh worktree's cold configure and build, quiet machine: build-trilogy 610 s
  before, 384 s with the parallel compiles, 324 s with the cache too (392 s when its configure first builds the entries);
  build-mono about 600 s, 183 s, 165 s. The rest is our own sources compiled per game (about 40% of the compiler's time
  is second and later compiles of a file); it is CPU-bound now (about 19 compiles at once on 24 threads). While a game runs,
  build at Idle priority on half the cores: `$env:CL_MPCount=8; cmd /c start "" /b /low /wait cmake --build <dir> --config
  Release --parallel 4 -- -nodeReuse:false -p:EnforceProcessCountAcrossBuilds=false` (a reused MSBuild node keeps Normal
  priority). **`CMakeLists.txt` no longer sets `EnforceProcessCountAcrossBuilds`** (2026-11-19): a build killed mid-compile
  leaked the machine-wide compile slots it shared, and every later build hung with no cl.exe running
  (gotchas/msbuild-cross-build-semaphore); a tree configured from an older commit still sets it, so keep passing
  `-p:EnforceProcessCountAcrossBuilds=false` (harmless otherwise).
- **A build of latest for the owner to play: `tools/play-latest.ps1`** (2026-11-26; `-Games`, `-Ref`, `-Tests`, `-NoInstall`):
  a warm, locked worktree (`.claude\worktrees\play-latest`, its `build-mono`) moved to main, only the install's targets
  built, `deploy-asi.ps1` per game (the replaced files to `%LOCALAPPDATA%\MEVR\play-backup`, newest 3), then
  `clean-worktrees.py --apply` removes finished worktrees. 16 s with nothing changed; never a fresh worktree for this.
- Deploy: `tools/deploy-asi.ps1 -Game LE1` (needs the ME3MM ASI loader). The log is at
  `<Win64>/Logs/LE1MEVR.log` or `%LOCALAPPDATA%/MEVR/`.
- **Hot reload (default build):** `LE1MEVR.asi` is a small host; the code lives in
  `LE1MEVR_mod.dll`, which the host reloads within about a second of each rebuild (the
  `.modpath` file points at `build/Release`). So during a play session, just rebuild
  `MEVR-LE1-mod`; the user stays in game. Changes to `src/plugin/` (the host) need the game
  closed and a redeploy. Each generation is kept with its PDB in `%LOCALAPPDATA%\MEVR\shadow\<GAME>MEVR_mod.<launch>.g<N>\`
  (the newest 3 per game and any a crash report names; the skill `crash-triage` resolves them). Release builds use `-DMEVR_HOT_RELOAD=OFF` (one ASI; e.g. `build-mono/`).
- Script-level hooks must wait for the script packages to load (they aren't there at attach).
  `Mod.cpp` retries every second before installing the ProcessEvent hook (LE1: `ue3::runtime::Init`, then
  `Engine.Camera.UpdateCamera` through our reflection layer, research/34 stage 3; LE2 the same since 2026-11-14, M1:
  ME2's layout in `engine/GameAdapter.hpp`, research/le2-engine-access-discovery.md "M1: what ME2's code showed"; LE3 the
  same since L3-1; **no game falls back to LExSDKv2 since 2026-11-16**, T04, research/34 section 6.4: with the layer off
  the game features stand down, and `engine/Legacy` is the LE2 diagnostic host's only).
  Engine reads go through `src/ue3/` (handles, `Params`); LExSDKv2 use belongs only in ReflectCheck's reference side
  and the LE2 diagnostic host (`MEVR_LE2_DIAGNOSTIC`), never in a module a players' build compiles (the hooks and RVAs are ours since stage 4: `core/Hook`'s
  `hook::Context`, every raw address in `engine/Addresses.hpp`, research/34).
- Hotkeys: not F-keys (bound in game), not backtick (UE console). `]` toggles VR (the XR
  session) on and off, and with it every VR feature: once a session runs, alternate-eye stereo,
  6DOF, hand aim and arm IK all come on; VR off turns them off. The rest are dev overrides:
  `[` switches between head-tracked and screen mode; `\` cycles the head path (render-only /
  camera / off); `'` cycles the desktop head simulator (sweep / nod / off, used while VR isn't
  head-tracked); within a session `;` (stereo), `/` (6DOF), `,` (hand aim: shots follow the right
  controller, on foot) and `.` (VRIK arm IK) switch one feature each, until the next `]` on;
  `=` toggles the automatic virtual screen for conversations, cutscenes and menus (default on);
  `-` toggles the lockstep (game thread waits for each Present; default off). These are for our
  own renderer (LE2/LE3); on LE1 Halcyon's keys apply instead.
- Motion controllers reach the game as Xbox pad 0 (`game/GamepadBridge`, XInput hooks; Halcyon's host consumes the same flags).
  On foot in VR with `[PowerWheel] on = 1`, X is reserved for the hand power wheel, including taps before it opens;
  it is neither game X nor a legacy RB source. Other game modes keep X. Mapping
  is in `game/GamepadMapping` (unit-tested). The bindings are ours only (`core/xr/Input`, on Halcyon's session; it
  has no action set): Touch, Index, HP Reverb G2 (`XR_EXT_hp_mixed_reality_controller`, enabled by Halcyon's
  instance only when the runtime lists it, `[MEVR]`), WMR (`microsoft/motion_controller`: trackpad click = A, no B),
  Vive wands (trackpad = stick, no A/B) and `khr/simple_controller` (no grip, no sticks). A limited profile logs
  `halcyon bridge: controller profile ...: <what's missing>`. Nothing depends on a menu or system button.
- Physical grenades and melee (LE1, `game/Throwables` + `core/ik/Throwing`, research/20,
  `[Throwables]`): a new grip squeeze (either hand by default since 2026-11-07) at the grenade slot (left side of the chest) takes one, a fast
  release throws it (the game's `UseGrenade`; its disc re-aimed from the hand in a post-handler of
  `BioGrenade.LaunchGrenadeAtPoint`), a slow one puts it back; a fast stroke with an enemy in reach
  is `TryMelee`. Claimed squeezes run before holsters; a left squeeze in the support grip's zone is the
  support grip, never a grenade. X is the hand power wheel only on foot while `[PowerWheel] on = 1` (tap or hold).
  `grenadeButton = 0` ships by default (and `hands = both`); an old `grenadeButton = 1` and `hands = right` move once behind `[Throwables] powerWheelX`.
  An explicit later `grenadeButton = 1` restores game X on foot only with the hand wheel off. **Melee is the gesture only** (research/20
  "Gesture only", 2026-11-05): B no longer melees on foot (`meleeButton = 0`, migrated once); with the weapon away the
  right FIST (grip and trigger) punches through `BioPlayerInput.ActivatePower(Pistol_Whip)` (`meleeFist`; the left hand
  doesn't, its trigger and grip are the squad's); both hands share one cooldown that also waits out the game's melee
  power's (`ik::throwing::RouteMelee`, `MeleeWait`). `mevr melee punch|strike` tests it without controllers.
  **One melee for the trilogy** (2026-11-17, the owner: "B on ME2 and ME3 works as on ME1", melee is ME1's fist gesture;
  research/20 "The trilogy's one path"): `game/Melee` is the one dispatcher (`Strike`: ME1's order of reasons) over each game's
  adapter (ME1 `TryMelee`/`ActivatePower(Pistol_Whip)`; ME2 `TryMelee`, the held weapon's `MeleePowerName` and its BioPower's
  cooldown; ME3 its native admission, `TryMelee`/`TryHeavyMelee`), and `ik::melee::Gestures` the one gesture core (rules
  `Physical`: ME1's two detectors exactly, `tests/MeleeTests.cpp` compares; `Staged`: ME3's rules, its stroke melee on by
  default since 2026-11-17 as on ME1 and ME2 (`[Throwables] melee`; `mevr melee requests|gestures on|off`), the heavy
  "chamber and strike" opt-in until the owner's question 7, `mevr melee heavy-gestures on`). `game/Throwables` only feeds ME1's strokes (`melee::StepPhysical`, its
  body frame); ME2's feed is `melee::Tick`. **B is kept from the game on foot in VR on every game** (`melee::AdjustPad`,
  `gamepad::kFlagNoMeleeButton`; ME2 lost its `TryMelee`, `TryExitCover` and `LeaveWorld` on B there: question 16), and
  ME2 has no punch with the weapon away (holstered, its pawn holds no weapon and its melee is the held weapon's), and squad placement
  stands down only while B really reaches the game (`melee::BIsGameButton`). Logs `melee:`; `tools/le2-halcyon-run/melee.ps1`,
  `melee-b.ps1` (B with a TryMelee call trace and a canary).
- No cover snapping, physical crouch (LE1, VR on foot; `game/Posture` + `core/ik/Posture`, research/23,
  `[Hands] noCover`, `physicalCrouch`, `crouchBelow`/`standAbove`/`crouchDwellS`): ME1 takes cover by
  itself (BioPawn's native test, no button; A only leaves it). `engine/cover_acquire` pre-hooks that
  test (`0xAB1430`, mod side) and skips it for the player's pawn; a cover already taken is left with
  `TryExitCover`. A real crouch below 0.75 of the standing eye height (hysteresis 0.85, 0.2 s) is
  `BioPawn.ShouldCrouch` (ProcessEvent), on physical changes only: L3 still toggles in between.
  **The crouch follows you** (`[Hands] crouchFollow = 1`, every game; the owner, 2026-11-18; research/23 section 8.2): a change the
  game makes against your real posture (not L3's) is put back once its reason is over (ME2 stands a crouched Shepard up to walk
  with the weapon away: he crouches again when he stops), unless the game undoes it again within 1.5 s twice (`ik::posture::
  CrouchArbiter`'s `restoring`/`insisted`; log `posture: the game stood Shepard up while you are crouched (...)`); a push of the move
  stick is a passing reason, never an insist (`ik::posture::FollowGateFor`, research/23 section 10.2: ME1 and ME2 stand him up at
  the push, before he moves), and a drop to the calibrated crouch is never a lean (`LeanDepthLimit`). ME2's crouch at cover by
  script: `tools/le2-halcyon-run/cover-crouch.ps1`. **L3 crouches on
  the sequels** (`[Hands] crouchClick = 1`, section 8.3): the mod toggles `Engine.Pawn.ShouldCrouch` and the host keeps that L3
  from the game (`kFlagModCrouchClick`, host-only `keepCrouchClick`; their L3 is the map's). On by default since the owner's yes
  (question 20, 2026-11-18), every game: `[Hands] crouchMinDropM` 0.25 (the calibrated threshold sat 15 cm under standing: a
  reach crouched the owner) and `crouchLeanRatio` 1.0 (a drop that took the head forward at least as far is a lean).
  **VR cover** (research/23 section 6, 2026-11-05; `core/vr/VrCover` for all three games, `game/VrCover` LE1; `[Cover]
  protect`, `reachM` 1.2): the game's cover cut (LE1 `ProxyTakeDamage`'s cone: all of a hit from the cover's front beyond
  3 m on Casual and Normal, 90% above) for a VR player whose head is hidden from the shooter by a surface within reachM of
  the eyes (traced from the eyes): inside that damage call only, `engine/call_function`'s answer handlers (a call without
  parameters answered, with the calling frame's Locals) say `IsInCover` true and `IsInCoverLeaning` false for the player
  and `BioPawn.CoverNormal` holds the surface's facing until the call returns; the game's own code does the rest. The head
  raised over the cover is the game's "leaning out". Logs `vr cover:`; snapshot `"mod"."vrCover"`; `mevr cover [on|off | test | pawns | hit <damage> <n>]` (`hit`: the game's
  own `BioActorBehavior.TakeDamage` on Shepard from pawn n's place with a weapon's damage object, health and shields before and after;
  `probe <yawDeg>` finds a surface). Measured on the fake headset: covered, no damage; exposed or off, full damage.
  **ME2 has all three** (research/23 section 7, 2026-11-14, ME1's keys and defaults): no snapping is one CallFunction frame
  post-handler (`BioPlayerController.FindPlayerCover`'s answer inside `TryAcquireCover` made false for the player: A and the
  sprint into cover never snap, A's use and lane E's out-of-cover mantle untouched; `MassEffectGuiManager.ShowCoverWidget` followed
  by its `HideCoverWidget`); the crouch is `Engine.Pawn.ShouldCrouch`; VR cover answers `SFXGame.ModifyDamage`'s
  `IsInCoverLeaning`/`IsInCover` and gives its cone's `CoverLink.GetSlotRotation` the surface's facing (`BioPawn.CurrentLink`
  holds CoverLink's class default object for that call). `mevr cover snap on|off|auto | acquire | where | links | put`.
  **The owner's "almost magnetic" cover (2026-11-18, research/23 section 7.6):** the run's log had no cover entry of the game's
  (IsInCover never true, A at cover refused); `posture: cover watch:` (ME2) names the controller's state changes, cover fields set
  and the pawn carried with the stick at rest. **VR cover's level look** (section 7.7, the sequels): the games' cone ignores the
  shooter's height, so a surface on the flat line from the eyes toward the shooter covers too (`[Cover] judge = either`, `line` the
  eye line alone; ME1 unchanged); every hit's detail logged (`vr cover: a hit from ... | judged from the real eyes H m over the
  floor ...`). **Crouched, Shepard's crouched head judges** (section 7.8, the owner's yes 2026-11-19, every game, ME1 too): while
  the game has Shepard crouched (L3, the physical crouch, a seated player's L3) every look traces from his crouched head over his
  floor (`vr::cover::JudgingEyes`: his animated head bone, 0.88 m on ME2, which ME2's low cover, 0.94-0.98 m, is built to hide;
  the engine's crouched eye, 0.99 m, peeks over; `EyeHeight` never lowers; ME3 crouches its animation only in cover, so there its
  low-cover pose's head, 0.80 m, `engine::adapter::kCrouchedHeadOutOfCoverUnits`), never above the real eyes; each hit's line names the
  eyes; `mevr cover eyes`, `top <yaw>`, `crouch on|off`; check `tools/le2-halcyon-run/crouched-cover.ps1`. **ME3
  too since 2026-11-17** (lane FP3, research/trilogy-first-person.md): `[Hands] noCover` refuses `SFXGameModeDefault.FindCover`
  inside `TryAcquireCover`, and VR cover's real-slot rule (`game/Le3Cover.inc`) follows it, each answer logged; neither seen
  in a fight yet (research/le3-combat-fixtures.md's first check). **ME2's shorter wait before the shields recharge in cover** (the owner, 2026-11-16; research/23
  section 7.5; only ME2 has the rule): `SFXShield_Base.Tick`'s same two questions answered while the head is hidden from every
  awake hostile within 40 m, by cover within reachM from at least one (`vr::cover::Shelter`; `[Cover] recharge = 1`; `mevr cover
  regen [as <n>] | recharge on|off`; log `vr cover: the shields' wait before recharging: ...`).
  **Level scripts that wait for the game's cover** (research/23 section 9, 2026-11-26; gotchas/script-waits-for-refused-game-state):
  ME2's Lazarus tutorials (and ME3's checks of the kind) loop until the player is in the game's cover, which VR refuses;
  `game/ScriptedCover` (rule `core/vr/ScriptedCover`) answers them from the body while `posture::RefusingCover()`: within
  `[Cover] scriptedReachM` (1.0 m) of one of the asked cover's slots, not past it, crouched at low cover, measured from the pawn
  moved by the head's real step since the recenter (at most 0.75 m; `scriptedFrom = eyes`, the owner 2026-11-27: real steps and
  leans count; `body` the pawn alone; never the eyes' world place, which sits 0.35 m ahead of ME2's pawn). The scripted checks
  (`SFXSeqAct_IsInCover`, `SFXSeqCond_IsInCover`) through an answer handler on `BioPawn.IsInCover` inside a SequenceOp's
  `Activated`; the native `SFXSeqAct_IsPawnInCover` (LE2 0xBC1D00, LE3 0xC2E150) through a post-hook on its Activated
  (`engine/KismetCoverCheck`). `[Cover] scripted = 0` off; `mevr cover scripted [on|off|auto|test]`; logs `scripted cover:`.
  **One sprint for the trilogy** (the owner, 2026-11-16, "Unified sprint"; `game/Sprint`): the binding's `OnHold StormOn` reaches
  StormOn through ProcessEvent (a timer), so a CallFunction skip never saw it (the game's own sprint ran on ME1 from 2026-11-06 to
  11-16); now StormOn runs and its intent `BioPlayerController.bWantsToStorm` is withdrawn right after (both hooks' post-handlers),
  and the faster run raises GroundSpeed and CombatGroundSpeed by the game's sprint speed over `Pawn.GetMaxSpeed`. Logs `sprint:`.
- LE1 level camera (`game/view_level`, `core/vr/ViewLevel`, [research/24](research/24-view-level.md)):
  each shot's recoil goes into the player controller's rotation (ControlRotation) and the rifles' pitch
  kick never fades (`RecoilFadeSpeed=0`); with the stick's pitch off (`decoupledPitch`) the world tilted
  (+30 degrees after 204 shots). A `PlayerTick` post-handler (before the camera update) holds its pitch and
  roll at 0 on foot while the hand aims, and drops aim assist's zoom-snap target; not in cover, the
  scope, the Mako or cinematic modes. The recoil is a hand pulse instead. `[Hands] levelCamera`,
  `recoilHaptic`; log `view level:`. Aim assist's friction and adhesion (`SFXModule_AimAssist.ViewFriction`
  / `ViewAdhesion`, which slowed and bent the stick's turn near enemies) are zeroed by CallFunction
  post-handlers under the same conditions (cover included; not the sniper scope or the Mako):
  `[Hands] aimAssist = 0` (1 keeps them), log `aim assist:` (research/24 section 7). **The gun model kicks instead**
  (research/24 section 8, mod only; `game/gun_kick`, math `core/ik/GunKick`, unit-tested; `[Hands] gunKick`, `gunKickScale`;
  the menu's Controls > Weapon drawn): each shot (the `SetWeaponRecoil` handler; its queued kick, else
  `BioWeaponRanged.GetRecoil`, else the weapon's last) turns the gun muzzle up about the hand and moves it back along the
  barrel (0.8-4 degrees, 0.4-2.2 cm by the recoil; a critically damped spring, peak at 22 ms, a tenth by ~120 ms; stacked
  under a soft cap of 6 degrees and 3 cm), half with both hands, its back motion faded as the sights' approach weight
  (`sights::RaisedWeight`) brings it to the eye. Arm IK's `Request::gunKick`, applied by the writer after the support grip;
  each call's kick goes to `bone_pose::WrittenGunKicks` (the last two: an attachment updated late shows the one before) and
  **`weapon::Current`, `BoneWorld` and `ModelInGunFrame` take it back out**, so the aim ray, the shots, ADS, the assist and
  the scope capture follow the controller; only the sight's published centre (the window, the eyepiece) is put back on the
  kicked model (`weapon::ToDrawn`). `mevr kick [recoilDeg] [shots] [ms]` fires synthetic shots. Logs `gun kick:` (heartbeat),
  the weapon line's `the gun kick taken out of N readings`; snapshot `"mod"."gunKick"`.
- LE1 guided calibration ([research/25](research/25-calibration.md), HostServices v15): our menu's Body &
  calibration > Start calibration (or the VR hands tab's Calibrate, or a one-time prompt for uncalibrated
  controllers: its 8 s delay and 45 s timeout count only while the session has input focus, and its text says where
  calibration lives later) runs about a minute in the headset
  (`plugin/Calibration`; look in `plugin/CalibrationDraw`, the main menu's style; offline look:
  `mevr-calibration-preview`): stand tall, T pose, arms ahead, crouch (or **I play seated**, also at height: skip crouch,
  use a standing body reference; Body & calibration > Play position changes it later, research/25 section 11), a pistol orb and two rifle orbs aimed
  at three targets (captured on a 1 s hold, no buttons; B back a step, both sticks held cancel), a red-dot
  check, save. Why an aim isn't captured is on the panel and the board; an aim off the other two is redone alone,
  and after two tries the agreeing pair is kept (`vr::calibration::AimSet`; rifle 4.5 degrees, pistol 3; research/25
  section 9); a cyan ring marks each hand's grab point (`[Calibration] grabOffset`). Solved in `core/vr/Calibration` (unit-tested): the gun frame (eye-to-target line, level) in
  the right GRIP frame, the line's offset from the grip, the eye, the rifle's foregrip, left trim and stock; **each empty
  hand's neutral trim** (research/25 section 10, 2026-11-06: the T pose and arms ahead, wrists straight, put the fingers along
  shoulder to grip; the two must agree within 35 degrees; the default hand frame turned the least way onto them, the roll the
  default's (a thumbs-up rule rolled hands palm up); `handTrimLeft`/`handTrimRight`; arm IK's empty hand is grip * trim, the
  `[Hands]` hand angle a fine trim around its 90/0/0 default, `hand_calibration::FineTrim`). A save keeps the last calibration's
  groups this run didn't measure (gun stances, eye, hands).
  Saved per controller type (interaction profile + headset) as `[Calibration.<key>]` (and the manual offsets'
  `[ManualCalibration.<key>]`, `[Calibration] prompted`/`last`) in **`%LOCALAPPDATA%\MEVR\calibration.ini`, one file for the
  three games** (since 2026-11-18, research/25 section 17, `core/vr/CalibrationFile`; `engine::CalibrationFile()`): a save is one
  `.tmp` moved over it, refused for the session if it was there but unreadable; `[Calibration.<key>.<GAME>]` there overrides only
  the keys it names; `[Calibration] use`, `eye`, `grabOffset` stay per game (`[Calibration.<GAME>]` in the three games'
  settings.ini since research/25 section 20). At host attach, before the mod
  (`plugin/ModLoader`), a controller type the file lacks is taken from the newest of the three games' `ASI\LE{n}MEVR.ini` (its
  `time`; this game's first on a tie) and the game's ini marked `[Calibration] shared = 1` (its old sections stay; a marked ini is
  not read again while the shared file exists). Log `calibration: [Calibration.<key>] taken from ...`. Dev builds: `[Debug]
  calibrationKey = <key>` in the game's ini stands in for the controller type (the fake headset names none). Setup's report
  includes the file; uninstall deletes it only with the `%LOCALAPPDATA%\MEVR` box. `game/BodyCalibration` applies it: the barrel follows grip * trim (not the aim pose), the gun's sight is
  moved onto the calibrated line (`gunShift`, the assist on top), the foregrip point takes the left grip,
  two-hand aim keeps the calibrated hands line, the shoulder zone, the crouch thresholds, the holsters'
  eye height. While it runs the game sees a neutral pad and the mod no controllers. `[Calibration] use = 0`
  or no measured section: measurements as before (a chosen seated position still applies). Log `calibration:`.
- LE1 body holsters (`game/Holsters`, `core/ik/BodySlots`, research/19): a right-grip squeeze at a
  body slot draws that weapon through `SFXGameModeDefault.SwitchToWeapon` (ProcessEvent). The
  right grip holds the gun (`gripHolds = 1`): let go at its slot to holster (`TryHolster`; while the draw still
  animates, `IsSwitchingWeapons`, the game ignores it, so the holster waits for the switch's end unless the grip
  closes again), elsewhere it goes back after `releaseGrace`; the grip is never RB. **Quick grabs** (research/19 section 14,
  2026-11-26): a squeeze up to `[Holsters] grabBufferS` (0.2 s) after the hand left a slot, or begun that long before it got
  there and still held, takes that slot's gun (`body_slots::Step::buffered`); on ME1 a grab's draw is followed until the game
  takes it (`DrawWait`: the click then, not at the call; asked again every 0.1 s while the grip holds it, up to 4 s); a cast
  with the weapon away kept the pawn busy 3.6-3.7 s (its finished `BioActivePower` waits a fixed 3 s for casting-animation
  flags no animation clears): game/PowerWheel clears them once it's finished (`mevr powerwheel unarmed finish on|off`); each
  visit's log names the hand's offset from the slot's centre and the grip's peak. **The right stick click held 0.3 s opens
  the game's power wheel, let go closes it, a tap casts nothing** (the user, 2026-11-05; research/19 "Hold only"): the mod calls
  `EnterPowerWheel`/`ExitPowerWheel` itself (`gamepad::PowerHoldFromStickClick`) and the click is never RB (`kFlagModPowerHold`),
  because the game's RB casts the mapped power for any press under its 0.3 s; `powerWheel = y/x/b` are still RB.
  Contact haptics while the hand is in a slot
  (host `core/vr/Haptics`); the slots scale with the standing eye height from the floor (host
  `core/xr/Floor`, STAGE). Seated uses fixed-metre head-relative reach points instead (research/19 section 12): raised,
  forward hips, adjustable `seatedHipRight/Left`, `seatedShoulderRight/Left`, `seatedGrenade`; `seatedWeaponWheel = 1`
  permits the native weapon wheel's draw on close as a seated button fallback. Squad weapons: below. Settings:
  `[Holsters]` in `ASI\LE1MEVR.ini`.
  **Only holsters draw** (`onlyHolstersDraw = 1`, 2026-10-25): on foot in VR with tracked controllers, once the
  CallFunction hook is in, the game's own draws with the weapon away (`SFXPawn_Player.DrawPrimaryWeapon`: melee and
  grenade buttons, the weapon wheel, the holster key's toggle) are skipped by `engine/call_function`'s skip handler (it
  consumes the call's EX_EndFunctionParms; only for a script function without parameters), with a short buzz in the
  right hand. The trigger too (RT is `SFXGameModeBase.FireWeapon`, which draws first), without the buzz (a fist pulls it).
  **The skip only works since 2026-11-04** (research/19 "The trigger's draw"): FFrame is packed on 4 bytes, `Node` at 0x14 in
  LE1 (`engine::adapter::kFrame`), and the old 0x18 made every skip fail silently. Medi-gel and powers still draw (callers `SFXGameModeDefault.UseFirstAid`, `TryUseMappedPower`,
  `EnterPowerWheel`, matched against the skip handler's caller; the lead's decision 2026-10-26). A grenade taken with
  the weapon away is ours (`holsters::AllowGameDraw`). Logs `holsters: the game wanted to draw your weapon (<caller>):
  refused`, `... for <caller>: let through` and, for a draw by any other route, `holsters: the <gun> came out without a
  holster grab (triggers, grips)`. The shotgun's slot is the left hip (`hipLeft`, a cross-draw).
  **The sequels** (2026-11-16, research/le2-vrik.md "Holsters on the sequels"): the same module with each game's names (the
  inventory chain by family; ME2's draw `BioPlayerController.SwitchWeapon` then `BioPawnBehavior.SetActionState(1)`, holster
  `TryHolster`, drawn `BioPawn.ActionState == 1`); only holsters draw on every game (the owner, 2026-11-16): on ME2
  `BioPlayerInput.IsCombatEnabled` is answered false inside FireWeapon, TightAim, TryReload and Next/PrevWeapon while the
  weapon is away (one rule, `RefuseGameDraw`); ME3 keeps no holstered state. The module asks `ue3::runtime::Up()`.
  **ME2 in a fight** (the owner, 2026-11-18; research/le2-vrik.md "A gun let go in a fight"): TryHolster refuses in combat, so a
  let-go there calls its own last step, `BioPawnBehavior.SetActionState(0)` (`[Holsters] combatHolster = 0`: the refusal); a let-go
  mid-reload, mid-power or mid-transition waits up to 4 s; a draw nobody asked for (the wheels' `Deactivated`, `OnCombatStart`,
  Kismet: native `SetActionState(1)` no hook refuses) is put back at once unless a power runs or a wheel's order waits.
  **The owner's answers of 2026-11-17** (docs/trilogy-plan.md questions 13-15): a grab's draw asks `IsCombatEnabled` first on
  every game, ME1 included, and a refusal is the refusal buzz; ME3's heavy weapon in hand refuses a grab at a slot (a switch
  would throw it away: `body_slots::Input::switchLosesHeld`); on the sequels the right stick click the mod owns never reaches
  the game as R3 (their R3 opens the area map; host-only `gamepad::Options::keepPowerClick`), ME1's R3 still does.
- LE1 body under the player ([research/29](research/29-body-follow.md), `core/ik/BodyFollow`, `game/BodyFollow`):
  first person, Shepard's whole body (the `Root` subtree; never `God`/`Camera`) turns by what the spine's 30
  degrees can't (the explore pawn faces where it runs) and slides under the view (feet that step after the
  head's pivot, `[Hands] leanM` 0.20, at most `bodyMoveMaxM` 0.75); the spine leans the head bone to the
  pivot. Re-anchors on start, recenter (host floor counter) and tracking jumps. `[Hands] bodyMove = 0`: the
  old spine-only lean. Log `torso:`; snapshot `"torso"`. **Moving, the legs keep the run** (2026-11-04, research/29
  "The legs keep the run"; `core/ik/BodyFollow` `LegsFollow`, `TorsoGoal::legsWeight`): with `Engine.Actor.Velocity`
  above 60 u/s the legs keep the pawn's facing (where the run, strafe and backpedal animations point) and the spine
  twists up to `[Hands] legsTwistDeg` 60 from them; the whole body turns only by the rest, keeping its side when
  backing up (`legsFollowMotion = 0`: the old rule; log `torso: legs:`, snapshot `torso.legs`; replay
  `tools/make-walk-recording.py`'s walk with `-Inputs`). Room-scale (the pawn following real steps past the cap) is
  designed there, not built.
  **Squatting or bending, the body goes down to the head** (research/29 "The eyes inside the body", 2026-11-18, the owner's
  "I could clip and look into my own body"; `[Hands] crouchBody = 1`, every game): the slide kept the animated height and
  the lean the spine's length, so a squat of 20 cm or more, a bend or a kneel below the game's crouch put the eyes inside
  the collar and chest (`tests/EyesInBodyTests.cpp`, LE1's skeleton); `TorsoGoal::crouch` moves `Root`'s subtree along its
  up until the head bone is where it sits under the eyes standing (and up to a head above it, the legs straightening:
  `crouchBodyUp = 1`, on by default since 2026-11-19, the owner's yes: an L3 crouch with the player standing had left the
  body 0.65 m under the view and the arms short of the controllers; the game keeps him crouched, VR cover judges from his
  animated head read before the lift; an old file's 0 moves to 1 once, marker `crouchBodyUpMoved`,
  `settings_file::MoveDefault`), as far as both legs allow (`ik::LegsRoom`), and the planted legs keep the feet on the floor
  with the knees bent (`ik::LegUnderBody`). Logs
  `torso: crouching with you`; snapshot `mod.torso.result.bodyLiftM`; run `tools\eyes-in-body.ps1`.
  **Standing still, the feet planted** (research/72, the skeleton audit, 2026-11-14; `[Hands] steadyIdle`, off by default until
  the headset check): the idle animation moves `Root` (hip height) 2-3 cm in the mesh's space, 16 cm in a fidget, over planted
  feet; the slide pins `Root` under the view, so the feet slid; the torso's `feetCorrection` (`Root`'s animated offset from the
  mesh's origin, turned with the body) and the writer's `bone_pose::Leg::planted` put them back. **Audit the skeleton** with
  `mevr camera trace <s> [label]` (the pawn, the game camera and 14 bones each tick, `%LOCALAPPDATA%\MEVR\camera-trace-*.csv`),
  `python tools/skeleton-audit.py` (bones against `Root`, the camera against the pawn) and the run `tools/skeleton-audit.ps1`.
- **Hand contact with other characters** (every game, research/73, the owner's design 2026-11-18; `game/HandContact`, core
  `core/ik/HandContact`, unit-tested; `[HandContact]` in `ASI\<GAME>MEVR.ini`: `on` 1, `handRadiusM` 0.045, `rangeM` 2.5,
  `maxPeople` 8, `haptic` 1): each tick arm IK drives the hands first person, every other visible BioPawn within rangeM of
  Shepard becomes capsules from its own bones by name (`PartsFor`: spine, neck, skull, collars, arms, the hand past the wrist,
  thighs, shins; fingers, face, props, helpers, twist bones never), in arm IK's request (`Request::contact`, component space,
  unscaled with the goals); the writer (`engine/BonePose` `ApplyContact`, after the gun kick, before `PoseArm`) pushes each
  hand's palm sphere out of them, keeping the side it came from, a support-held left hand moving with the right. The
  controller is untouched (holsters, gestures). A click on contact and a hum while pressed. Nobody is pushed. Log `hand
  contact:`; snapshot `"mod"."handContact"`; `mevr contact [on|off|auto|people]` on all three games. Not yet run in a game.
  **The gun in the hand too** (research/73 section 5, 2026-11-24, the owner's "Alyx-like" collision; `[HandContact] gun`,
  `walls`, `otherHand` 1, `gunRadiusM` 0.025): the gun is a capsule along its bore (`ik::hand_contact::GunOnHand`, from
  `weapon::Grip`) moved with the palm as one rigid thing out of people and walls (`PushOutHeld`); walls are two
  `Engine.Actor.Trace`s a tick (`FillGun`: the right upper arm to the wrist, then the wrist along the gun past the muzzle;
  pawns and the player's own things passed over), each a `Wall` that holds off only what its trace showed beyond it (the
  arm's: the palm and the whole gun; the gun's: the gun from the hit on); the free left hand stops at the gun (not while the
  support grip holds or blends it; eased back in over 0.25 s). The shots follow the drawn gun (game/weapon takes only the
  kick out), so a gun stopped at a wall shoots from where it is drawn. `mevr contact gun|walls|otherhand on|off|auto`. Seen on ME1's fake
  headset 2026-11-24 (a pistol held off a locked door, research/73 section 5.3); people and the free hand not yet.
- **The gun in either hand** (every game, research/89, the owner 2026-11-24: "flip the squad powers and mirror them";
  `game/GunHand`, rules `core/vr/GunHand`, roles `core/vr/Handedness`, the hold `core/ik/HandMirror` + `engine/BonePose`
  `Mirror` ported from the unmerged `left-hand-mode` branch; `[Controls] eitherHand` 1): with the weapon away the free hand's
  grip at a holster draws into that hand; with both hands on the gun (the support grip) the gun hand letting go passes it;
  0.3 s with the gun away the right hand is the gun hand again. **While the left hand holds it the host publishes the
  controllers in ROLE order** (HostServices v49 `setGunHand`; `handedness::ToRoles`: the hands swapped, the sticks and the menu
  button kept on their controllers, `controllers::State::gunInLeft` set): every feature's `right` is the gun hand, so fire,
  aim, holsters, sights, kick and the squad arc follow it and the squad trigger, power wheel, biotics, support grip, grenades
  and voice radio go to the free hand, mirrored; the mod's vibrations go back to the physical controller (ModLoader). The
  holsters need no change (the swap is a new squeeze to the pad mapping's grip latch). Arm IK drives each arm from its role's
  controller (`RoleOfBody`), the hold computed as a right hand's on Shepard's left arm and mirrored by the writer in the gun's
  plane (Prop01's subtree carried by a virtual right hand, `MirroredGunHand` for game/weapon's grip and the support grip);
  the fingers from the physical controllers (`Physical()`, `gunSide`); the right-grip calibration stances give none for the
  left hand (the runtime aim pose). `mevr gunhand [status|left|right|auto]`; logs `gun hand:`; snapshot `"mod"."gunHand"`.
  Seen on ME1's fake headset 2026-11-24 (research/89 section 6: the pass, the left-hand hold, the left hand's own draw at a
  holster; replays with `make-walk-recording.py`'s `lgrip` and `lat@X@Y@Z`); firing left-handed, ME2 and ME3 not yet.
- LE1 body at the player's size ([research/58](research/58-body-scale.md), floor lock 2026-11-07; `core/ik/BodyScale`,
  `core/vr/FloorLock`, `plugin/FloorLock`, `game/BodyScale`): ordinary on-foot first person puts the common eye centre at
  `pawn.Location.z - CylinderComponent.CollisionHeight + unitsPerMeter * live STAGE/LOCAL_FLOOR eye height`, independent of
  recenter posture, animated camera bones, mode offsets and vertical framing. Both eyes share the correction before metric
  eye offsets and head look; `HostServices` v34 publishes the corrected centre/pose to ViewAnchor, IK and sights (host and mod
  deploy together; current HostServices v48). `[Body] floorLock = 1` by default; file-only `0` opts out. The temporary
  0.1.0 default-off workaround is superseded by the held-camera fix (2026-11-07): world UI, conversations and map holds
  capture `corrected centre Z - common framing Z` using the captured camera's rotation, then framing is added once.
  A wrist/conversation hold retains its on-foot scale factor and cylinder-floor pivot, despite mode 7/5 disabling fresh correction.
  Physical crouch lowers the view once; button crouch keeps gameplay state while the real head controls height. Mako, cover,
  third person, director/3D/flat screens, front end, menus and the galaxy's own camera are excluded; world conversation/map holds
  carry the corrected on-foot base. Missing/stale floor samples fall back, warned once. `constantEye` keeps horizontal placement;
  `cameraOffsetUp`'s vertical contribution is absorbed (the shipped -0.082 is -4.1 uu, not -8.2).
  `[Body] scale = auto` (default) uses calibrated standing eye height, else a frozen standing STAGE reference, over Shepard's
  standing holstered unscaled eyes above that same cylinder floor. The reference settles once per skeleton after a standing
  grace period, excluding physical and game crouch; no animation/recenter chase. Shepard's side is saved per mesh in
  `[Body.Shepard] <package.mesh> = <m>` (2026-11-09, research/58 section 8): the next load seeds it at once, the run still
  measures and rewrites it past 1 cm (`StandingReference::Seed`/`Measured`). Scale is clamped 0.85..1.25, approaches at 0.1/s;
  `off`, or a number. The writer scales every bone except Camera/God about that floor and inversely maps goals first, keeping
  hands on controllers. `mevr body scale <s>|auto|off`; logs `floor lock:` and `body scale:` (reference named), snapshot `"floorLock"`
  and `"mod"."bodyScale"`. [verify] PS VR2 height, slopes/stairs, held views and gates in the headset; replay needs a recorded floor fixture.
  **Through a native traversal move** (ME2's vault, gotchas/floor-lock-through-a-traversal-move): the mod's sample says so
  (`PawnSample::traversalMove`), and `vr::floor_lock::MoveHold` holds the pawn's floor where it stood below the game's camera
  until that camera has settled after the move (within 2 cm; else eased after 1.5 s): the pawn steps up to 1.1 m at a time
  under a smooth camera. Log `floor lock: a traversal move began`, `... the traversal hold released`.
  **In a scripted walk the body is the player's** (`worldBody = player`, research/69 "The body in scenes in the world" and
  "The legs under the player"): the body follower slides Shepard's bones to where the player stands while the script moves
  his actor, the legs stand by the writer's leg IK while the view rests and keep the script's walk while it moves
  (`worldLegs = stand | walk`, `bone_pose::Leg::stand`), and a script's black screen is a dip from black only for a change
  within `worldDipWithinM` (8 m; `cw::NearestChange`). **Since 2026-11-13 in every conversation shown in the world too**
  (research/69 "The body that stayed at the mark", gotchas/arm-ik-third-person-anchor): `conversation_world::BodyAway` is on there,
  so arm IK keeps the view's frame (it fell to its third person at the council hearing's opening and the body stayed at the mark
  for the whole scene); what places the player by Shepard's head reads his animated head (`MarkHeadOf`,
  `arm_ik::AnimatedHeadComponent`), never the one our body follower slid; a stick pushed through a cut walks only once let go.
  **The audit set replays tracked hands** (its `hands`, `make-walk-recording.py --plan`): without controllers the fake headset
  never runs arm IK; `eyes-off-body` and a 0.3 m gap are never excused by its baseline (`scene_audit.ABSOLUTE`).
  **A scene the script shows only under its black screen is shown as the walk to it begins** (`cw::ShownEarlyFor`, a table of
  exceptions; `[Cinematics] worldShowEarly`; research/69 "The council during the walk"): the walk with Anderson shows the
  hearing's level (`LevelStreaming.bShouldBeVisible`) and unhides Udina and the councillors, not Saren (a hologram only once the
  hearing attaches it) nor the hearing's own Anderson; the hearing still begins at the volume's streaming-done event; a walk
  ended without its conversation puts both back. `mevr stream show <package> [on|off]`, `mevr stream people <package>`.
  **The audit sees the body** (research/69 "Seeing the body in the audit"): `arm_ik::MeasureHands` (each drawn wrist against
  its controller in the player's frame, in view within 35 degrees; snapshots' `mod.armIk.hands`, records' `player.hands`), the
  rule `hands-off-controllers` (live and offline, never excused by a baseline), the replayed hands held up in view
  (`make-walk-recording.py --hands view`), a snapshot every 12 s on the session's `contact-sheet.png`, and `tools/audit-report.py`'s
  per-scene "what was measured" with `NOT MEASURED` lines and the set's `expect` checks (both fail a run; `mevr convo audit` prints a scene's live totals while it still plays). **Broken runs**
  (`conversation-audit.ps1 -Canaries`; test switches `mevr convo bodyaway off`, `mevr convo showearly off`): each must be caught;
  every bug the owner finds that the audit missed becomes one, next to its fix.
  **It sees what is drawn, the stick and the pictures too** (research/69 "Obvious bugs, measured", item 38): `body-not-drawn`,
  `person-not-drawn` (each mesh's `LastRenderTime`: the body with a wrist in view, people in view and in sight) and `near-plane`
  (the frame's `NearClipPlane`); `moved-by-pick` and `turn-ignored` (`mevr convo stick left|right ...` is the controller's stick
  through the wheel's latch; the runner's `-HoldThroughPick`, `-StickTurnAt`); the snapshots' `eye-flat`, `hud-black`, `wheel-cut`
  (`audit-report.py`, a snapshot at each first wheel); `black-panel-on-foot` (game/AuthoredMoment); which scene played
  (`sceneSeen`, a scene's `startEntry`); the session judge's `flash` (a conversation in the world handing over to a GUI screen,
  mode 7, no longer flashes the 3D screen or the flat panel: `[MEVR]` seams in xr_session.cpp's decision, and the mod's
  "handing over", `State::holdPad[1]`, for 300 ms after one ends: `MevrBridge::ConversationHandover`). `eye-height` (the drawn eyes over the floor under them against the headset's) and `opening-off-mark`; the set plays at body
  scale 1.185 (`bodyScale`), `-Long` the hearing to its end. Any of them fails a run (`FAIL_RULES`). Their broken runs share one game
  (`"game": "opold"`: `mevr convo hide body|person on`, `nearplane off`, `sticklatch off`, `stickturn off`).
  **The game's camera shakes are off in VR** (`game/CameraShake`, research/71, 2026-11-12, [verify] in the game): the guns'
  and the Mako's screen shakes (`SFXWeaponStatsBase.FiringShake`/`TightAimFiringShake`, `BioVehicleWheeled.JumpShake`/
  `BoostShake`: `TheShake`'s amplitudes scaled at the source by `[Comfort] screenShake`, 0 by default, originals put back)
  and the body's camera shakes (the AnimTree's `CameraShake` nodes, types Run, Rifle...: `SFXCameraMode.bIsCameraShakeEnabled`
  cleared on the first-person on-foot modes unless `[Comfort] viewShake = 1`); the menu's Comfort > Movement rows Camera
  shake and Running sway. Log `camera shake:`; snapshot `"mod"."cameraShake"`; `mevr shake [screen <0..1> | view on|off]`.
  **The game's camera collision is off in first person** (`game/CameraCollision`, `[Game] cameraCollision`, research/69 "The
  camera that fell to Shepard's knees", 2026-11-11): each camera mode's `bCollisionEnabled` pulled the first-person camera
  (0.5 m ahead of the Camera bone) back to the bone when anything stood just ahead of the face, and Halcyon drew the eye
  behind the knees; cleared on the current explore/combat mode while the view is head-tracked on foot, journalled, put back.
  **The player's body boxes are padded for the culling camera** (`engine/BodyBounds`, 2026-11-10, research/69 "The body that
  stayed culled", gotchas/culling-camera-ahead-of-the-eye): the engine culls with the game's camera and Halcyon draws the eye
  behind it by the render-side view offset (0.43 m with the shipped "view back" framing, GPU matrices only), so Umbra's frustum
  missed the body right under the eye at some head angles (a whole conversation at the Council's podium); a post-hook on
  `USkeletalMeshComponent::UpdateBounds` (`0x58EEC0`) grows the body's and its pose followers' boxes by the offset's length
  plus 15 units and calls the engine's Umbra hand-over (`0x25CFE0`) again (padding `Bounds` alone leaves Umbra the tight box).
  Log `body bounds: the body's boxes are padded`.
  Independently of floor lock, ArmIk sets `bConsiderAllBodiesForBounds` on the driven player body and its pose followers,
  through journalled masked reflection writes; rechecks new pawns/meshes and restores changed live components at unload.
  Logs `body bounds:` once per pawn/mesh; `floor lock: world UI hold start` shows raw/base/common/IK Z and their delta;
  `floor lock: IK hold start` shows the saved floor pivot and frozen scale. Headset culling verification remains pending.
- LE1 weapon drawn, like exploring ([research/38](research/38-combat-stance.md), `game/CombatStance`, rules in
  `core/vr/CombatStance`; `[Hands]` in `ASI\LE1MEVR.ini`, on by default except `exploreStance`; our menu's Controls > Weapon drawn): VR on
  foot, first person. `exploreStance` (A, mod; **off by default until the headset confirms the redesign**; no menu row since
  2026-11-04, the owner: file-only until then): drawn and
  standing (not crouched, in cover or scoped), the player's AnimTree `CombatMode` node composes from its NonCombat child:
  `engine/bone_pose`'s pre-stage writes the two child weights around UpdateSkelPose and puts them back, so the tree still
  ticks as combat and every notify fires; it acts only once the node's `NodeTickTag` showed the tree ticks before the
  hook (`stance: [verify]`). **The arms keep the combat pose** (2026-10-25 redesign: the explore animations also drive
  `Prop01`, the gun's bone, and `LHIK`, the foregrip, so the gun sat differently in the hand and the foregrip wandered):
  each upper arm and everything below it (hands, fingers, `Prop01`, `LHIK`; never `Camera`/`God`) is put back, after the
  explore compose and before arm IK, at the combat pose's place relative to its parent (`core/ik/PoseGraft`), learned per
  skeleton and weapon type from calls composed as combat (the first standing draw of each type shows the combat pose until
  it holds still, about 0.15 s); AnimatedHands' left hand is the combat one on the gun. No learned pose: no explore
  compose. `constantEye` (B,
  host): a `[MEVR]` seam in Halcyon's `FpOwnAndWrite`, `MevrBridge::ConstantFpEye`: every standing mode's Offset = its
  own HookOffset minus the explore eye; crouch modes keep Halcyon's, except while the player is physically crouched
  (the mod's `gamepad::kFlagPhysicalCrouch`, 2026-11-04): then only the real head lowers the view (`[Hands] crouchDrop = 1`:
  the old double drop; research/38 "the physical crouch keeps the eye"). `exploreRamp` (C): the combat speed ramp set to the
  explore one (restored). **`linearWalk = 1`** (C, default; research/38 "Linear walking", 2026-11-12, a player: the game's
  acceleration felt like the third-person game's): in VR on foot every speed ramp (`m_fMaxDesSpd{,Tac}{Accel,Decel}Rate`) reaches
  the stick within `linearWalkS` (0.1 s; the game's 0.67 s each way exploring) and `Pawn.AccelRate` takes a 600 u/s run from a
  standstill in the same time (`vr::combat_stance::WantedRamp`, unit-tested; never slower than the game's; each value put back if
  still ours); log `movement: walking follows the stick`, and `movement: response:` (the speed 0-0.8 s after each stick push or
  let-go, the pawn's turn meanwhile, the ticks the game's start/stop/skid steps played and the fraction the push set) measures
  it. **`linearStick = 1`** (2026-11-13, research/38 "The start step and the speed from the push"; the owner: half a push should
  walk, the VR convention): the speed in proportion to the push, `PlayerTick`'s post sets `BioPawn.SetDesiredSpeed(MoveMag /
  linearFullAt)` (0.9; MoveMag = |`PlayerInput.RawJoyUp`, `RawJoyRight`|, the push past the game's dead zone) after the game's
  `PlayerMoveExplore`/`PlayerMoveCombat` (a CallFunction post notes which ran; the walk toggle, crouch, cover, ignored input and
  the sprint stay the game's); **`startStopAnims = 0`**: `BioPawnBehavior.m_bEnableStartAnim`/`StopAnim`/`SkidAnim` cleared in VR on
  foot, put back if still ours (the start step held Shepard 0.15-0.19 s after every push, the stop step slid him and rebounded);
  on ME2 and ME3 the explore tree's `BioAnimNodeLocomotionStart`/`-Stop` nodes' root motion requests are answered with RMM_Ignore
  too (`UpdateStartSteps`; ME2 since lane M2W, its turned starts had come 0.3 s late: research/38 "ME2's late start").
  Measured: a run within 0.1 s of the push, the stop at once; half a push 167 u/s (1.7 m/s; the game's 75), 0.68 267, 0.8 333.
  `mevr findplayer [pawn|behavior|controller]` puts the player's object at
  `mevr props 0` / `setprop 0` (find, which names every object, ran past the console's 10 s). `drawRate = 6` (D, 1..10; the animation still plays, so every notify fires): the WeaponEquip node's Draw/Holster sequences play faster (their Rate
  while playing). Logs `stance:`, `constant eye:`, `movement:`, `draw:`; snapshot `"stance"`.
- LE1 comfort ([research/31](research/31-comfort.md), HostServices v17; the menu's Comfort page, `[Comfort]` in
  `ASI\LE1MEVR.ini`): `turn = game` (default, the menu's Smooth) keeps the game's own turn (per-camera-mode
  `SFXCameraInput`, logged; its rate can't be set, so the menu has no turn speed: user, 2026-10-23); with `snap`
  (`snapDeg` 30/45/60 per flick, re-armed near the centre, 0.25 s apart) or the file-only `smooth` (`turnSpeed`
  deg/s, linear) the mod turns the player itself on foot (`game/Comfort`, rules in `core/vr/Comfort`,
  unit-tested). The game then sees no right-stick X from the controllers (`gamepad::kFlagModTurns`;
  a real pad's still turns). The yaw goes into ControlRotation in the **mod's tick, before arm IK**, the pawn
  turns with it when it faces the controller's way (combat; `Actor.SetRotation` via ProcessEvent), and
  `view_anchor::NoteTurn` maps the view as the next camera update shows it: no frame with the arms or shoulders
  posed for the old heading (body follow's state is in tracking space: no re-anchor). Not in the Mako, wheels,
  squad menu, scope, cover, menus. The vignette (`vignette`, `vignetteStrength`, `vignetteWhen = turn|move`): the
  mod sends a target each tick (`setVignette`), the host fades it over 0.15 s and draws a head-locked quad in a
  VIEW space of its own (`plugin/Vignette`, first of our quads in `HalcyonOverlays`; nothing while unwanted; not
  in `xr_session`'s loop). `walk = hand` (`kFlagHandWalk`): the host turns the controllers' left stick to the
  left controller's flat yaw before Halcyon's `moveFollowsHead` turn (`WalkTowardHand` in `HalcyonBridge`). The menu's Walk
  toward offers Where I look and Left hand only (Body, `moveFollowsHead` off, brought back Halcyon's "look left, move right"
  bug: removed 2026-11-04, the owner; also gone: Advanced's Look speed, head rotation not 1:1, `MELEVR.ini` only). Logs
  `comfort:`, `vignette:`, `halcyon bridge: the mod turns ...`; snapshots `"comfort"` and a `vignette` layer.
- LE1 conversations and cutscenes on a 3D cinema screen ([research/52](research/52-cine-3d-screen.md); `[Cinematics]` in
  `ASI\LE1MEVR.ini`, on by default; our menu's Comfort > Conversations and cutscenes: In VR / 3D screen / Flat screen): a VR cine
  renders both Stereo 2 passes at the game's own projection from two parallel cameras on the director's camera (head look and
  lean parked; `PlanStereo`'s screen branch, mode 1) and each eye's render goes on its own quad (eye visibility) at one pose,
  fixed in the room by `PlacePanel` (`widthM` 2.9, `distanceM` 3.5: 45 degrees, the typical shot's own angle; since the
  owner's first headset trial, 2026-11-06, research/52 "In the headset"). Each eye drops `depth / (1 + depth)` of its width on
  opposite sides, which puts infinity `depth` (1.0% of the width; 1.5% was cross-eyed) behind the screen; the cameras' distance
  follows each shot's lens (planned at most 80 degrees: a conversation's first frame reports the gameplay window) so the scene
  `convergeM` (0.8 m at 100 units per metre; 1.2 until 2026-11-12) away lands on the plane; infinity's disparity is capped at 80%
  of the eye distance (`core/vr/CineScreen`, unit-tested); the render hook scales the cameras' spacing to the lens the frame is
  drawn with (`MetricPass::lensTan`, `ScreenLensScale`: the plan knows only the previous frame's lens, so a scene's start used
  gameplay's). **The game's UI stands on its own layer** (`uiLayer`, `uiForwardM` 0.5 m in front of the screen: the HUD panel,
  cut to the band, `OverlayFrame::screen*`; the game pointer on that plane, `CineScreenPointerPlane`): in the eye images the
  crop put the wheel and subtitles behind the faces they cover, which crossed the eyes (research/52 "Cross-eyed", measured with
  `tools/cine-screen-check.py`). The screen shows the eye image's middle 16:9 band (`aspect`; 0 = the whole, nearly
  square image) and runs at the headset's rate (`fullRate`; 0 = Halcyon's `cineFpsCap`, half the display rate). `[MEVR]` seams
  in xr_session.cpp (decision, park, projection, lean, plan, submit, the pace, and the conversation movie at its authored size
  instead of Halcyon's half-size VR layout: the wheel 1.75x larger); host `plugin/CineScreen`. Logs `cine screen:`, `[VRSTATE]
  ... -> 3D screen (MEVR)`; snapshot `"cineScreen"`. It stays where the sequence began (`overlay::ScreenPanelSettings`: one kind for
  conversations and cutscenes, 3 s gaps, no follow). **A floor and a horizon around it** (`backdrop`, `backdropBrightness`;
  research/52 "A floor and a horizon"): `plugin/CinemaBackdrop` + `CinemaBackdropDraw`, a projection layer under the screen, every
  pixel's ray meeting the floor at the player's real floor or the sky; procedural until the game's textures are cached; offline
  `mevr-cinema-preview`; log `cinema backdrop:`, swapchain `backdrop`. **A dip from black** when the view changes between the world,
  the screen and a cinematic's flat movie (`fadeS` 0.35 s, 0 off; `core/vr/TransitionFade`, host `plugin/TransitionFade`: the frame's
  last layer, a head-locked black quad; log `transition fade:`).
- LE1 conversations in the world, first person ([research/59](research/59-conversations-in-world.md), HostServices v33
  `setConversationWorld`; `core/vr/ConversationWorld`, `game/ConversationWorld`, host `plugin/ConversationWorld`; **off by default**,
  `[Cinematics] conversations = world`, live): in game mode 5 the player stands at Shepard's place (the view on foot if fresh, else
  his head bone + the first-person eye offset, facing his pawn), head tracked, both eyes, full rate; the place follows his head
  bone's jumps past 0.8 m that last 3 ticks (`FollowHeadSettled`); the menu's Comfort > Conversations offers it as **First person (experimental)** since 2026-11-11 (the owner: "We can release this feature as experimental"; a labelled preview from 2026-11-10, out of the menu 2026-11-07 to 2026-11-10; the default still the 3D screen; one row's text in `assets/menu/main.rml`). The mod holds it at render time through the galaxy map's `CalcSceneView` swap and
  `view_anchor::Hold` (arm IK, body follow); `MevrBridge::ConversationInWorld` in five `[MEVR]` seams in xr_session.cpp (not a cine,
  the second eye's gate as gameplay, the conversation movie's authored layout, the cine capture boundary: else the UI stays in the
  eyes, `[NOLETTERBOX]`: else a 16:9 band) and one in head_aim.cpp (the first-person hides). The conversation movie goes to the
  HUD panel; its subtitle band goes on a quad under the speaker's face, the game's own wheel on a quad above the left hand (the
  stage centred top to bottom on the frame, unlike the HUD's: `DefaultSubtitleCrop`/`DefaultWheelCrop`). The conversation camera's
  depth of field blurs the room: `scale set DepthOfField False` while it lasts, back to BIOEngine.ini's value **read before** (the
  game writes the live value there). Measured whatever the mode (logs `convo:`: moves, jumps at cuts, gaze, each shot against
  Shepard's place): conversations teleport actors onto marks at camera cuts and half the shots are Shepard's own face. **People
  are kept where they stand** (`worldStay = 1`; research/59 "Keeping people in place"): the placements are native, so a jump past
  30 units in a frame (under 6 m) is undone with `Actor.SetLocation` in the `Camera.UpdateCamera` post-handler (before the draw: 0 of
  25 seen in a drawn frame), bodies keep the facing the scene composed while the game's own look-at chain (eyes 25, head, neck and chest 50
  degrees each; `HMM_PLR_lookAt_Def`) does the looking, **by each person's part in the line** (`worldTurn = roles | look |
  always | off`, default roles; `cw::RoleOf`/`AttendAs`, research/69 "Who attends to whom", 2026-11-10, the owner: everyone
  pivoting toward each speaker looked unnatural, and when Udina speaks Anderson need not face him): the speaker and the one
  spoken to (`m_pSpeaker`, `m_pListener`) look at each other, a bystander glances at the speaker only within
  `worldGlanceDeg` (70) of its facing and never turns its body; targets go through the game's `BioPawn.SetLookAtTarget` at
  rank 100 (the game's own, authored tracks among them, are 99999 and stand; the pawn's target is `m_oLookAtData.m_oTarget`,
  the conversation's `m_LookAtList` is empty in staged scenes); the pair's chains reach further (`worldLookReach` 0.4: each
  controller's `mc_pDefinition` pointed at a copy with a stronger `m_fConversationStrength`, journalled, put back); a body
  re-faces only for the player, within `worldTurnWithinM` (4 m), past `worldTurnComfortDeg` (80) for a second, to
  `worldTurnSettleDeg` (40), and goes back `worldTurnHomeS` (3 s) after its last line with him, by an eased turn that also
  sets the pawn's desired rotation (else its physics turns it back; LE1 has no turn-on-the-spot animation for these people:
  `RequestTurnInPlace` does nothing for them); never while the player stands within 1 m of where the stage composed Shepard,
  nor for someone seated (head bone under 0.62 m above its place: Joker in his chair; `cw::MayReface`, research/69 "Virmire and
  the cockpit"). `worldTurnLog = 1` traces yaws. Checked in the ceremony on the fake headset:
  0 body turns, the speaker's head 12 degrees short of the player at 77. The player's place follows Shepard's
  head bone only when a jump lasts 3 ticks (`FollowHeadSettled`). **The director's near plane is kept off the player's view**
  (`worldNearPlane = 1`, 2026-11-10, research/69 "The first shot", gotchas/conversation-camera-near-plane: a conversation's camera
  writes `LocalPlayer.NearClipPlane` per shot, 0.3 to 2.8 m, which from the player's eyes removed the floor underfoot, the
  player's own body and whoever stood near; the `Camera.UpdateCamera` post-handler writes the on-foot plane back while a world
  view is held; `mevr convo body` / `worldBodyLog = 1` print every hide flag, the last render time and the near plane), and the
  camera hold below is **off by default since then** (it was built for that symptom, did not cure it, and with the Umbra
  eye-matrix lever culled the body). **The game's camera can be held there too** (`worldCamera = 1`; the
  owner's QA 2026-11-06: the render-time swap alone left culling and texture streaming at the director's camera, 5-9 m away in the
  comm room: assets missing): the `UpdateCamera` post-handler writes the place into the POV after reading the director's. The wheel
  is in front by default (`wheelHand = front|left|right`); **the scan's 21 set pieces go to the 3D screen** (`cw::IsSetPiece`,
  `worldSetPieces = screen|world`). **The opening is accepted** (research/59 "Part A and Part B", 2026-11-09; `worldOpening =
  accept|keep`): the stage's first placements stand until the first drawn world frame, then the player's place is taken from
  Shepard's mark facing the owner under a dip from black (`cw::State::cut`, `Fade::Cut`), and **everyone is brought into view**
  (`worldArrange`, `worldArcM` 2.5, `worldViewDeg` 60: the conversation's people and the squad checked with `cw::InView` and the
  shots' line of sight; those out of view seated on an arc around the player centred on the owner, `cw::ArcSeats`, on the floor,
  facing the group's middle, `worldFaceMiddle`, each in the seat that lets the pairs who talk to each other look at each other
  within `worldGlanceDeg` most easily: every line's speaker and listener from `m_EntryList`/`m_ReplyList`, `cw::CountPairs`,
  `cw::SeatsForPairs`, log `convo: seats for the pairs`, research/69 "Seats for the pairs"; squadmates outside the conversation beside the player, `cw::SquadSeats`,
  `worldSquadBeside`; research/69 "The composition of groups"). The Citadel arrival had put the player and squad at the spawn
  point. In an opening without a cut, the conversation's people out of view within `worldSeatWalkMaxM` (8 m) walk into their
  seats with the AI instead (`PlanSeatWalks`).
  **People walk to their marks with the game's own AI** (`worldWalk = 1`, the default with the world mode since 2026-11-11;
  research/69 "People walking to their marks"; `0` off, `2` the old slide, `3` the engine's walking, which moves nobody: measured,
  it falls back to the slide): a mark the stage asks for during a line (withheld at
  the source, logged `the stage asks X onto a mark`) is walked to after 2.5 s by `BioAiController.PushMoveToPoint`, once four
  holds are lifted for that walker only: its AI enable counters (`m_nALLEnabled`/`m_nStackEnabled`, raised to 1 and lowered by
  as much after, `cw::AiEnableDeficit`), the conversation's ban on AI movement (`DoesGameModeAllowMovement` answered true),
  its paused speed (`BioPawn.SetDesiredSpeed(1)`), and **the gesture mode** (`BioPawn.m_bInGestures` cleared: while set the
  animation tree's `Actions` node plays `Gestures` over `Posture`, where locomotion lives; put back however the walk ends,
  and a walk the stage retargets ends first, its AI move and counters let go: the Codex review, 2026-11-11). Only marks 1.5 m or more away, or steps within 60 degrees of the person's facing, are walked (`cw::WalkWorthIt`: a step
  back or aside keeps its place). Arrives within 0.25 m on the floor, then turns to the stage's facing; an AI that doesn't move it 8 units in 2 s
  leaves it where it stands (its gesture mode put back); a hidden person (C-Sec's Wrex where the plot hasn't reached his scene) is never walked,
  nor anyone whose animation tree has nothing under the action node's `Posture` (people animated by gestures only: out of the
  gesture mode they stood in the reference pose; `HasPosture`, research/69 "People animated by gestures only"). `worldWalkLog = 1`: the walker's gait (ankles), properties, controller state and
  animation tree to `%LOCALAPPDATA%\MEVR\walk-probe`. Seen on the fake headset (Anderson mid-stride in the medical bay).
  `mevr convo [dump | world on|off | pick <slot> | skip | end]` (pick only with the wheel up: a pick between lines crashed the game;
  `end` is the world's own early end, `BioWorldInfo.EndCurrentConversation`: the conversation's `EndConversation` alone left the
  world updating it, and its next tick crashed now and then, research/69 item 37).
  Snapshot `"mod"."conversationWorld"`. The host trusts the mod's word (sent every tick) 1.5 s, and through a stall of the game
  thread up to 10 s (`cw::StillFresh`, the engine ticks counted in `crash::gGameTicks`: a stalled tick's frame is presented before
  the mod sends again, and showed the 3D screen; research/69 item 40; `mevr convo stall <ms> [afterS]` tests it; log
  `conversation world: the game thread stalled`). **Every conversation, classified** (research/59 "The survey and the scan"):
  `tools/conversation-scan` (C# over Legendary Explorer's library, no game, 33 s) + `tools/conversation-scan.py` sort all 491 into
  free 78, stage 171, remote 19, walks 23, **framed 18** (authored camera cuts: the set pieces, Saren, Sovereign, the Council) and
  ambient 182 (every line ambient: barks, whatever their auto-continue replies), and gives each a **verdict** for First person (`--verdicts`: screen 21 = framed or Shepard walked by the game, check 26 =
  wide stand-off stages and NPC walks, world 387; `--set-pieces` prints `cw::IsSetPiece`'s list: generated, never typed); `tools/conversation-survey.ps1` (+ `.py`) plays a map's conversations in the game through its Kismet actions
  (`-Streams`: area by area) and tabulates the mod's `convo: summary` lines (28 played, 0 jumps drawn). It opens maps: back up the
  saves first. **Any conversation in two minutes, no save** (research/59 "The launcher"): `tools/conversation-launch.ps1 <name>
  [-World on] [-Snapshot]` (`-List <text>`) reads the catalogue (`conversation-scan.py --catalogue`: each start's persistent level,
  chunk, placed owner and facing), opens the level, streams the chunk's volume in, stands Shepard 1.5 m in front of the owner facing
  it and fires the start action. It waits for the chunk (`mevr stream chunks`: each streaming level `<package> loaded=<0|1>
  visible=<0|1>`) and teleports 50 units up (Virmire's teleport into an unloaded chunk fell to the kill plane); a chunk the plot
  shows through a named streaming state (the medical bay's wake-up; the catalogue's `streamStates`, from the volumes' states the
  scan records) is streamed with `mevr stream state <name> on` (a loaded `BioSeqAct_SetStreamingState`'s own `Activated`, else the
  world's `m_WorldStreamingStates` entry and every volume's `Retouch`; `mevr stream states` lists them; research/59 "The launcher's
  gaps closed", [verify] in the game); never `streamlevelin` (it froze the game, 2026-11-09). **From the career's own plot:
  `-Save <career save> [-Rewind beat.json]`** (research/59 "A save instead of open", "Replaying a beat"): `tools/le1-save.py` (MIT,
  our own reader/writer of LE1 `.pcsav` from Trilogy Save Editor's structs; round-trips every save byte for byte; level, area,
  place, facing, plot values; `diff <before> <after> --rewind-out` lists what a beat set, by the plot's names, and `write --rewind`
  puts it back; ctest `mevr-le1-save`) writes the career's quicksave at the owner over the game's own `QuickSave` (else `QuickLoad` refuses it: "cannot be
  accessed") and the console's `QuickLoad` loads it (the game must have that career loaded; `write --stream-state MAP:STATE=1`; a player's own quicksave is never replaced; `-Load menu`: `<career>_MEVR.pcsav` through the Load
  screen, which lists saves once at the game's start). Save folder backed up to `%LOCALAPPDATA%\MEVR\save-backups`, `-RestoreSaves`
  undoes it. A rewound beat (Avina's first meeting) replayed 6 of 6 times; console `QuickSave` makes the after-save. **The walk-up scenes flow**
  (research/59 "Flowing conversations", 2026-11-09, the owner's cheaper-but-riskier choice; `[Cinematics] worldFlow = all | off`,
  default all, with the world mode; `game/ConversationFlow`): the game plays a conversation start whose first entry is flagged
  `bAmbient` as its own barks (`UBioConversation::StartConversation` takes the first entry of `m_StartingList` whose plot
  conditional holds and copies its flag; no conversation mode, camera or stage; an ambient conversation never turns into one;
  interrupted beyond the start's `m_fInterruptRange`, else `BioWorldInfo.m_fConversationInterruptDistance`, 25 m), so the mod
  flags the **chain starts** (plays that can never reach a `REPLY_STANDARD` reply, the wheel: Garrus and the Executor arguing, Wrex
  at C-Sec, Udina's arrival lines) on every loaded `BioSeqAct_StartConversation`'s conversation before the script fires it, from
  the scan's generated table `cw::FlowEntries` (`conversation-scan.py --flow-list`: 64 conversations, 249 entries; chains behind an
  unconditional start, set pieces, transmissions, the game's own narration and chains with plot effects after their first line left out; `--flow` the table), journalled and put back when the setting goes off. The
  scan runs when the streaming levels' loaded/visible set changes (the object table's count doesn't move for a chunk; the flags
  land within a second of its load). **Checked on the fake headset 2026-11-09** (research/59 "Flowing conversations" > "In the
  game"): Noveria's Juleth ambush and Olar execution played as barks on foot, no camera cut; a chain start plays only when the
  game's start choice reaches it (its plot conditional, and no unconditional start before it: `sta30_krogan_cutscene`'s never
  does); the ambient subtitle on the HUD is [verify]. `worldFlowLeashM` (-1 never, metres) sets the live chain's interrupt range;
  `mevr convo flow [list | rescan | restore]`; logs `convo flow:`. **A flowed line keeps its subtitle** (`worldFlowSubtitles`,
  default 1; research/69 "Subtitles for flowed lines"): the game draws none for ambient lines, so with the player's subtitle option
  on (the conversation's `m_nSubtitlesMode` 0) the line's text goes to `BioSubtitles.DisplaySubtitle` every 0.25 s with a 0.6 s
  life, in the bottom render mode (3, journalled, put back after the scene): the ambient mode's text stayed in the eye images,
  6 pixels tall; the bottom one reaches the HUD panel. **The player walks during a conversation** (research/59
  "Walking during conversations", 2026-11-09, the owner's ambitious route; `worldMove = 1` default with the world mode,
  `worldMoveLeashM` 3.0, `worldMoveSpeedMS` 1.4): after the opening and while the wheel is down (its stick is
  the wheel's) the left stick moves Shepard's pawn along the head's facing inside a leash around the owner (`cw::StepPlayer`: slides
  along the circle, only nearer when outside), on the floor (`FloorZ`; a 60-unit drop or rise refused) and not through walls
  (`LineOfSight`), with `Actor.SetLocation`; the held view, the IK frame, the head-bone anchors and his kept place move with it, so
  keep-in-place and the jump follower never undo the walk. Nothing ejects a conversation by distance (the interrupt range is
  ambient-only). `mevr convo walk <x> <y> [seconds] | off` is the stick without controllers (the replay's don't reach it); without
  a VR view the facing is the held view's yaw. **Checked on the fake headset 2026-11-09** (research/59 "Walking during
  conversations" > "In the game"): 5.47 m walked during the Garrus wheel conversation at C-Sec, nobody snapped, the conversation
  ran on; the squad stays put. **Not through people** (`worldMoveClearM` 0.7, since the first walk went straight through Garrus):
  a step ending within the clearance of a conversation actor, a squadmate or the owner is pushed out along the line from them
  (`cw::KeepClear`), so the stick walks around people; someone already nearer (the squad's formation stands them 0.7 m off)
  keeps the distance they stand at and steps slide round them (refused whole, Zabaleta's sidestep moved 0.24 m in 3 s). **The work toward first person for every conversation
  is [research/69](research/69-conversations-everywhere.md)** (2026-11-09; a status table and a log; read it before touching this
  feature): a line's plot effects (its state transition, its Kismet node event) are on the path ambient and full conversations
  share, but an ambient one can be cut short (distance, any other conversation starting) and loses what it didn't reach, so
  chains with effects after their first line stay conversations, and during a flowed scene (ambient, on a line we flagged) the
  game's barks are refused and another level scene's start is **held and fired again when the scene and its follow-up are over**
  (`worldFlowNewcomers = hold | refuse | through`, `worldFlowProtect`; the first of the "scene rules": the decision
  `cw::DecideNewcomer` and the queue in the unit-tested core, facts and `SequenceOp.ForceActivateInput` in `game/ConversationFlow`;
  research/69 "Scene rules" is what a scene builder would take over; a let-through banter cut the Garrus argument to 0.5 s in the game); every stage placement goes through `UBioConversation::SetPositionRotator` (0xC862D0: PlaceActors at the
  start, each line's SetFacing track), pre-hooked to withhold the place and keep the facing (`engine/ConversationHooks`,
  `worldStaySource`; with `ABioWorldInfo::InterruptConversation` 0xB60460, both installed when the world mode is asked for);
  `Actor.SetLocation` is `UWorld::FarMoveActor` and fires touches, so a walk step that would change which `Trigger` /
  `TriggerVolume` Shepard overlaps is refused (`worldMoveTriggers`, `Actor.PointCheckComponent`); scenes with no place for the
  player (pawn hidden, far from the owner and out of sight, most shots from over 8 m) are named in the log and the summary
  (`worldAutoScreen = on | all | log | off`: on, the default since 2026-11-11, sends the presence rules' scenes to the 3D screen and
  only logs the far shots, which named the Council's hearing and Benezia, both good in first person; research/69 item 10). **In the game (fake headset, 2026-11-09):** the hooks install; the medical bay's wake-up
  scene, which `open BIOA_STA00` alone starts (its level is the docked Normandy's, under the Citadel's map), ran with 28 placements
  withheld and 0 undone; the walk found 9 triggers there and stopped at the first one's edge; at C-Sec two barks were refused over
  the flowed Garrus argument and Chorban's conversation was held and started 1 s after the wheel conversation that follows the
  argument. The presence rules are not seen in the game yet. **The sweep** (research/69 "The sweep: plan" and "progress"; every
  conversation run unattended and judged): `tools/game-slot.ps1 take -Holder <who> | return | status` borrows the game folder
  and gives it back hash for hash (a lock file; `tools/deploy-asi.ps1` refuses to deploy over a held slot); the catalogue's
  level per start comes from the levels' streaming lists (the scan's `level` records: the Normandy's plot chunks open the
  Citadel, Eden Prime or Ilos); `tools/conversation-sweep.py predict | plan | judge` (risks per conversation from the data,
  the runner's work list, and the judge of a pass with a baseline and a canary set; ctest `mevr-conversation-sweep`); a flowed
  scene ends with `convo flow: summary {...}`. `tools/conversation-sweep.ps1 -Plan <plan> [-Pace skip|shepard|full] [-Fire
  action|event] [-ReachOnly] [-Resume]` is the runner (per level open, per chunk stream with Shepard floating, per scene place,
  fire, drive; a watchdog restarts the game; never `tail` its log with a tool that locks it). **Sample, don't run everything**
  (the owner, 2026-11-09): `plan --sample --per-place 1 --reach <reach-scenes.jsonl>` takes every authored scene, a few of
  each other shape and of each level's place risks (133 of 290); `canary` writes the canary plan from
  `tools/conversation-canary.json` (run it before a pass; its broken run must fail); `conversation-sweep.ps1 -Pace opening` ends a scene once its opening has settled (the owner: only the transition matters);
  `tools/save-dictionary.py` says which scene each save on the machine was written for (or which scenes stand near a career's
  save) and the command that plays it (`%LOCALAPPDATA%\MEVR\save-dictionary.md`; research/69 "The saves and their tests");
  `conversation-sweep.py saves` writes validation saves for the headset, the player in front of each scene of
  `tools/conversation-headset-sample.json` before it starts with the plot its script checks set (the scan's chain records each
  plot check and the output taken; `--remove` deletes them); a rewritten career save loads into a level the career never visited (Therum's battlemaster scene from John02 through
  `conversation-launch.ps1 -Save`; the runner has no save mode yet; never run the launcher's `-RestoreSaves` after the game
  slot's return: its backup is from mid-session and put three files back over the restored ones, 2026-11-10); a council run
  needs a fresh game process each time (a repeat in one process ends the hearing for other reasons), and a dozen restarts
  in a row can stall the EA app (quit EADesktop.exe, `launch-game.ps1 -Steam` again); the scan's `via.chain` is the way from a matinee's event to it action by
  action, and the runner fires the action behind a plot check when nothing comes of the first one; `moments` lists the 21 level-script
  matinees that walk Shepard as a plan. 32 conversations are voice-over only (`BioSeqAct_FaceOnlyVO`) and never enter the
  conversation mode. **`worldOpening = auto` is the default of the first-person mode since 2026-11-10** (the sampled pass: 120
  scenes, 30 stay, 29 walk in, 11 cut, 8 dips in all; `accept` is the old dip at every staged opening): no dip when
  Shepard's mark is where the player stands or within a walk in the same space (`cw::DecideOpening`); Shepard is put back at
  floor height where the player stood and his mesh settles 1.5 s before his head bone is read again; after such an opening
  his head bone no longer moves the view. An actor a matinee's move track moves is left to it (an authored walk; the
  summary's `trackWalks`), and a track's move of the player's own pawn is withheld in a first-person conversation
  (`trackHeld`). **The set-piece list is 13** (`cw::IsSetPiece`; the dancer's seat a seated scene since 2026-11-16): six framed conversations seen in first person with a place
  for the player are out of it (the scan's `SEEN_IN_WORLD`: the council hearing, the comm room with Anderson and Nihlus, the
  approach to Ilos, the archive door, Wrex at Fist's). **A walk-in nobody walks is guided** (`worldWalkInS` 5, 0 at once, -1 never; `cw::StepGuide`; the summary's `guidedM`):
  after five seconds without the stick the player is walked to Shepard's mark by the walk's own step (floor, walls, people,
  triggers), the stick takes it back, 2 s blocked ends it; a mark inside a trigger is not reached (the trigger guard:
  the council's podium is 13 m past one). **A walk-in can be walked by the view alone** (`worldWalkInWay = auto | body | view`, `cw::DecideWalkIn`, research/69 "The
  view walks", 2026-11-10, on the branch until the owner's headset test): Shepard stays where the stage has him, hidden,
  and only the held view walks to him (no pawn move, so no touch and no trigger guard); the two are one again on arrival;
  **since 2026-11-11 the conversational circle replaces the opening-time seats and the guided walk** (research/69 item 28, the
  owner's design): `worldCircle = 1`: people stay put until they first speak or are spoken to, then walk with the game's AI into
  a circle with the player (`cw::MakeCircle`/`JoinCircle`, the nearest free place, nobody crossing), which gathers round the
  player again after the player walks off and stands (`cw::ShouldRegather`, off by default since the second design); staged
  scenes (`cw::IsStagedScene`, `worldStaged`: Kirrahe's camp, the Council's scenes, the ending's) keep their marks and facings, the
  opening under a dip; `worldWalkInS = -1`, `worldArrange = 0`, `worldLookReach = 0` (the game's nods kept), `worldMoveSpeedMS` 1.4 (0.9 on 2026-11-11, back to 1.4 on 2026-11-12: the owner, so the scripted walks keep up);
  **second design (2026-11-12, the owner's answers)**: the owner stays (`worldCircleOwnerStays`), the circle forms only once the
  player is in the exchange (`cw::PlayerSoon`), people within 3.5 m join where they stand (**since 2026-11-22 only where nobody
  then stands in a line**: the owner's formation, research/69 item 46, all three games: `cw::MakeFormation` is a ring through the
  player and the owner, a triangle for three, a square for four, `cw::SeeEachOther` 20 degrees, the squad on it by the least
  walking in all, `worldCircleFormation`; **since 2026-11-22 evening clusters round the speakers**, research/69 item 48, all three
  games: `cw::PlanFormation`, Kendon's F-formation by the count (a triangle, a square, two rows of 3 and 3 for six, a ring from
  seven), the most lines ahead across from the player (`cw::LinesAhead`), the silent in a second ring, `cw::FormationScore`
  (nobody in a line of sight, no lines, 1.2-2.0 m, the least walking), `worldCircleClusters`; authored formations kept by rule,
  `cw::AuthoredFormation`: an audience, a rank with a speaker, a group facing you keeps its people, `worldAuthored = keep`;
  `scene_audit`'s `speaker-hidden`; a cutscene that parks Shepard at the level's origin is never followed, and
  `worldRemoteShots = screen` sends a remote shot to the 3D screen, the default since the owner's yes 2026-11-22, `follow` off; the comm room's transmission is filmed in the comm room (its Eden Prime footage is video on the room's screens) and plays in
  first person, Ashley's introduction goes to the screen at its first far shot; a moment's authored Shepard standing over 1 m from
  the player's eyes is hidden until it ends (`StepAwayBody`, research/76), and a parked Shepard is no walk to wait for; a remote
  shot on the 3D screen plays at half the game's rate in every game, `[Cinematics] remoteRate = half | full`, the mods'
  `StepFootage`, `plugin/FootageHold`, research/85; `mevr convo footage on|off|auto`), whoever takes part within 4 lines sets
  off early (`cw::UpcomingPeople` over the dialogue's graph, `worldCircleLookahead`), non-walkers (not PHYS_Walking, seated) never
  walk, the boundary `worldMoveLeashM` 4 m is around where the conversation began, the right stick turns (`[Comfort] turn`);
  **the squad's formation** (`cw::SquadFormation`, `worldSquadGather`, on since 2026-11-12, research/69 "The squad's formation,
  held"): the conversation's start moves the squad onto the stage's marks, so a squadmate that stood with the player (within 10 m
  of Shepard, at his height, on a floor) is put back before anything is drawn; each takes the spot on its own side
  (`cw::AssignSpots`) and walks there with the AI, held by the squad's own HOLD formation written quietly into
  `BioBaseSquad.Members` (`vHoldPosition`, `eFormation`: the `SetSquadFollowFormation` call makes the squadmate answer out loud),
  or is put there under a cut's dip; the old formation is put back at the end. **Stances from above** (research/69 "Stances from
  above"; the owner: judge conversations from a top view): `mevr convo stance [tag]` (or `mevr convo stances on`,
  `worldStances = 1`: after the opening, each walk, the end) writes everyone's place, facing, gaze, walk, held place, the circle,
  the boundary and a ray scan of walls and furniture to `%LOCALAPPDATA%\MEVR\stances`; `tools/conversation-stance.py` draws a sheet
  per conversation; `mevr convo ahead` says what still has to move, and `tools/conversation-from-save.ps1 -Stances` ends a scene
  once nothing will (the scan's stage walks too; `-Chunk` streams a chunk in by its volume; `--heads`: whom each face points at);
  **heads look at the player, not at Shepard's body** (`worldLookEyes`, research/69 "Heads that look past the player"): in a
  walk-in by the view his body stays on its mark and every look at "Shepard" (the game's at rank 99999, ours) aimed there, so
  while his head bone is half a metre (flat) from the player's drawn eyes a `SFXGame.BioLookAtTarget` kept at them takes his place
  (`StepEyes`; looks moved at their own rank and given back after; `GameLookTarget` reads it as the player); **the player is
  where the eyes are drawn, not the held place** (research/69 "Heads at the drawn eyes", the audit of 2026-11-12): `gC.hold` is
  the game's camera and the host draws the eyes 0.43 m behind and 0.18 m below it (its view offset), so `PlayerEyes()` (the tick
  frame's `headWorld`) is what the eyes stand-in, the re-face rule, the circle and the squad's formation take as the player, an
  opening's place from Shepard's head bone subtracts the offset (`FlatViewOffset()`, the last first-person view's offset,
  `gViewOffsetSeen`: the frame on screen as a scene opens can be another's; the eyes then checked once 0.3-1.3 s in,
  `gC.eyesMeant`; they had stood 0.34-0.75 m behind his head in staged scenes' cuts), and the right stick's turn (`TurnBy`)
  goes round the eyes (it swung them 0.85 m for a half turn); a facing the stage sets at once toward Shepard's body while the
  eyes stand in for him is turned to the player's eyes (`StageFacingForPlayer`, the summary's `facingsToEyes`: Girard's body
  faced the hidden mark); in a moment the stand-in runs over everyone shown within 20 m (`EyesPeople`, `NearPawns`; nobody in
  the six moments run had a look-at target: their faces are the matinee's) and the records follow it (`moment-begin`,
  `moment` every 1.5 s, `moment-end`; `mevr convo eyes on|off` for an A/B); **a scripted walk waits for a player who falls
  behind** (`worldWalkAlong`, research/69 "Walking along", the owner): with someone the matinee moves within 5 m of Shepard's
  track place, the matinee's `bPaused` is set while the player's eyes are over `worldWalkAlongPauseM` (3) behind, at a line's
  end (`BioIsPlaying`, `IsPlayingFaceFXAnim`), cleared within `worldWalkAlongResumeM` (1.5) or after `worldWalkAlongMaxS`;
  `cw::StepWalkAlong`; the view never joins a paused walk; in a moment the walk's boundary (`worldMoveLeashM`) is around
  Shepard's track place (`gMomentShepardAt`; around where the moment began it was a wall 4 m into Anderson's walk);
  `mevr convo follow on|off` walks along in tests; a matinee's own camera fade is not drawn in a held moment (`Camera.bEnableFading`
  cleared each camera update, `StepMatineeFade`; a change it covered gets the mod's dip; the walk-along pause had held the Spectre
  walk near black for 10 s; `mevr convo matineefade off` is its broken run), and the walk in a moment keeps clear of the people
  shown near the player and their heads (`NearPawns`: the stick had walked the view into Anderson's back; research/69 item 38);
  the opening's place from Shepard's head scales that head about the floor under it (`ik::body_scale::StandingAt`; about the
  view's pivot the owner's body scale lifted the view 0.7 m at the council hearing), a conversation that opens under the game's
  fade to black (a script's black screen or a matinee's fade within 1.5 s) is a cut (`OpeningFacts::coveredByBlack`, the
  owner's rule), and a walk-in's boundary is around its mark (research/69 item 39, "The view that floated"); **scenes are
  audited by rule** (research/69 "Auditing scenes by rule"): `tools/scene_audit.py`'s rules over the records
  (`conversation-stance.py --findings`, `--baseline-write|--baseline-compare <file>`; ctest `mevr-scene-audit`), the regression
  set `tools/conversation-audit.ps1` (`conversation-audit-set.json`, baseline `conversation-audit-baseline.json`), and the same
  rules live in every scene (`StepAudit`: `convo: audit: <rule>` once, the summary's `audit`; faces per person, a head
  whose axis is no face, a hanar's, left out as `faceAxisUnknown`; "behind" against the facing the scene gave, without the
  right stick's turns; `conversation-session.py` lists them); the records carry
  `player.eyes`, `bodyFromEyesM`, and `conversation-stance.py --audit` tabulates looks at the player against looks at his body;
  `conversation-from-save.ps1 -Lines N` (a stance per line), `-TurnAt N` (`mevr convo turn <deg>`); **a staged scene's
  new composition under its own black screen** (research/69 "Virmire's start from above"): the stage's moves of the others for a
  second after the script's black screen (`ScriptBlackScreen`, from game/AuthoredMoment) are taken at once (put on the mark by us
  where the game's call moved nobody); **the game's fade to black always moves the player** (`[Cinematics] worldBlackMoves = 1`,
  the owner 2026-11-16: a walk to the mark left players outside the elevator the script had put Shepard in, and the mission
  stalled; research/69 item 41): in every conversation in the world a mark over 1.5 m away is a teleport with Shepard under a dip
  (`TeleportPlayerTo`, a view walking apart joins him; a nearer one is walked by the simulated stick, `StartSteer`, `mevr convo
  goto [x y]`), and in a moment a jump of Shepard under the game's black (`UnderGameBlack()`) takes the view with him whatever
  the distance; **except the curated walks** (`cw::IsCuratedWalk`: the walk with Anderson to the Council; more by
  `worldCuratedWalks`), which keep the walk; `worldBlackMoves = 0` is the old rule (staged scenes only, a teleport only if the
  one spoken to moved, moments walked); **what Shepard stands on carries the player** (`RideBase`: his pawn's `Actor.Base`
  moving, a lift, moves the held view and every place the scene keeps; Therum's `lav70_trig04_elevator_ride` had left the view
  at the bottom of the shaft and `End` put Shepard back there; research/69 item 42), and **the stick walks everywhere but a
  seat** (`PlayerSeated`: his animated head under 0.62 m above his place for 0.5 s, not crouched); **the view sits with him**
  (`StepSeat`, any conversation in the world: his head 15 cm under his standing height, the view follows it into the seat and
  back up, 1 m/s, a 4 cm deadband, the legs the seat's), and the dancer's seat at Chora's Den is a seated scene
  (`cw::IsSeatedScene`, the scan's `SEATED_IN_WORLD`: staged, no longer a set piece; research/69 item 43); the stances follow
  a whole scene (`begin`, after each dip and walk, whenever someone moved a metre or turned 40 degrees; bystanders as `others`);
  logs `convo: circle:`, `convo: squad:`, `convo: stance:`, `convo: eyes:`, `convo: steer:`;
  while it walks, his hidden (unposed) head bone never moves the view, nor for 1.5 s after he is shown again
  (`cw::HeadFollowFor`; research/69 "The hearing that went third person": the owner's slot-80 run ended 4 m behind him);
  auto takes it when a moment's walk was still on its way as the conversation began (putting Shepard back from the podium
  then ended the council's hearing in its first tick in 9 of 16 runs: "The hearing that ended at once"), when the mark
  stands inside a trigger, or when putting Shepard back where the player stood is refused (`SetLocation`; the cut until
  2026-11-11, Hackett's call at the galaxy console). The council's hearing: no cut, 21 m to the podium, 4 of 4. A moment's view is held in the
  cinematic mode too (it was never rendered before: found by the first snapshots of one; **check what the eyes show with a
  snapshot, not a log line**), and where the script turns its black screen on during a held moment the mod dips from black
  in its place **only if the black screen covered a change in the player's view** (`cw::CoveredChanges`: someone shown in
  view gone, moved at once or new within 0.3 s; the Spectre ceremony's covered nothing and blinked in the middle of the
  owner's own walk). From the owner's ceremony session (research/69 "The ceremony in the headset", 2026-11-10; built, [verify]
  in the game): **a far shot's camera mode is unreadable, and Halcyon then cleared the first-person hides: the player's own
  body vanished on every line of the council's** (a second `[MEVR]` seam in `head_aim.cpp`'s unreadable-mode branch keeps
  them while `ConversationInWorld()`); **the left stick is the wheel's until it has been let go after a pick**
  (`cw::StickWalks`: still out as the wheel closed, it walked Shepard half a metre after every reply). **The fast loop is scenes from validation saves** (`tools/conversation-from-save.ps1 -All`, research/69 "The script's
  Shepard, the player's view; the fast loop", 2026-11-10): each save loaded through the loaded career's quicksave, its
  scene's first action fired, the stretch of log judged: ten scenes in nine minutes, no restart; **the runner's `open` resets
  the plot**, so a scene behind plot checks is only itself from a save. Since 2026-11-11 (research/69 "The coverage pass from
  saves") it finalizes a landing's squad screen, streams a chunk in by its named plot state (`actions` rows' `streamStates`),
  tells a bark scene by its voice (`mevr voices census`, rows' `barks`) and starts a galaxy-map call through the console's
  use (`mevr galaxy use`, as play does); **after 16 loads without the pause menu Halcyon's
  first-person table was full and the camera third person** (`[MEVR]` `FpPruneDeadOwned` in head_aim.cpp drops the dead
  entries now; look at the snapshots, not only the judge). What it brought: **a scripted walk's Shepard is the
  script's** (`worldMoments = view`, the default: the track moves his pawn, hidden, through every trigger; the view stays
  the player's, walks by the stick or guided along the way the pawn went, `cw::TrailTarget`, and joins it at rest; with the
  move withheld the Spectre ceremony never began for a player who stood still); **no flash of the 3D screen at a scene's
  start** (the cinematic switch starts a moment's view at once, `MomentMayStart`; on foot the mod tells the host it is
  "armed", `State::holdPad[0]`, and the host counts a scene as coming for 150 ms, `MevrBridge::ConversationWorldOrComing`);
  depth of field off during a moment too; a facing the stage sets at once is taken as a turn; `BioPawn.RequestTurnInPlace`
  turns nobody in a conversation. **After a headset session run `python tools/conversation-session.py` first**: it
  reads the mod's and Halcyon's logs of the last run and names, per scene in the world, what the player would have noticed
  (flash, dip and its cause, body-hidden, screen, pivot, reply-move, drawn-jump, body-strayed; research/69 "A played session,
  judged"). **People leaving a scene walk away first** (the owner, 2026-11-19, of Udina: "He just disappears";
  `[Cinematics] worldExit = walk | hold | off`, walk by default with the world mode; research/conversation-exits.md; rule
  `core/vr/ConversationExit`, ME1 `game/ConversationExit`, hook `engine/ExitHooks` on `UBioActorBehavior::execSetActive`
  0xBAAB60, the native a Kismet `ModifyPropertyPawn`'s "Active" row reaches through ProcessEvent): a deactivation of one of the
  scene's people in the player's view is withheld, the person walks off with `game/AiWalk` (to a place out of sight, else
  straight away; only places the AI's own `Controller.PointReachable` admits, 11 m at most: Udina walked off in run 4), and the same `SetActive(false)` goes through ProcessEvent once they are out of sight (or the player looks
  away; under a dip after 3 s with no walk; 25 s at most), the pawn then put back where it stood; squadmates, the next scene's
  people and their doubles (same tag), swaps, anything under the game's black screen and anyone whose own level streams out go through at once; a load,
  a screen, the setting off or an unload applies every held one. Live audit `vanished-in-view` (fails a run); `mevr convo exit
  [on|hold|off|auto|status|shots on|trace on|test <tag>]`; logs `convo exit:`; snapshot `"mod"."conversationExit"`. **The voices are placed** (`worldVoices = spatial | game`,
  research/69 "The voices, placed", 2026-11-10; the owner: the Council like an intercom, other scenes spatial): the game
  plays 82% of dialogue cues in the centre wherever the speaker stands (no attenuation node; LE1 is ISACT over OpenAL, not
  Wwise), so `engine/VoicePlace` post-hooks the ISACT source's update (`0x7BA90`) and, for a source whose audio component's
  `Owner` is a speaker within `worldVoiceWithinM` (8 m, kept to 10; `cw::PlaceVoice`), sends the head's place and "in the
  world" again through the game's own ISACT calls; further speakers stay the game's centred, full-level mix. ISACT only
  pans, so loudness is ours (`worldVoiceNearM` 2, `worldVoiceFalloffDb` 3 a doubling, `worldVoiceFloorDb` 6,
  `worldVoiceGain`). **Measure audio, don't guess:** `build\Release\mevr-audio-loopback.exe out.wav <seconds>` records
  what the PC plays and `python tools/audio-balance.py out.wav --from s --to s` gives each channel's level and the balance
  (Anderson 77 degrees to the right: +8 dB right, 0 in the game's mix; mirrored with the head turned round). Logs `convo:
  ... voice comes from where it stands`, `convo: voices:`, `voice place:`.
  **The game's audio for two ears: OpenAL Soft** (`[Audio] spatial = hrtf | soft | game`, default hrtf, read at attach;
  research/69 "OpenAL Soft as the mod ships it", 2026-11-10): the game's OpenAL (Creative's router `OpenAL32.dll` and its
  software device `wrap_oal.dll`) only pans; `plugin/OpenAlSoft` (host) loads `ASI\audio\soft_oal.dll` at the very start
  of attach and detours every router function OpenAL Soft also has to it, **all enabled at once** (MinHook's queue: the game
  opens its device during attach, and one-by-one hooks lost that race), the device and context through wrappers that ask for
  `ALC_HRTF_SOFT`; Creative's driver loaded by the time of the switch puts everything back. The game's import slots alone
  are not its route (GetProcAddress too). **No game file is replaced**: `tools/fetch-openal-soft.ps1` builds it from the
  pinned source release (static C runtime) into `external/openal-soft`; deploy-asi copies it to `ASI\audio`; package-release
  ships it in `payload\audio` with its licences and the source tarball in `licenses\` (LGPL-2.0-or-later; `-NoAudio`); MEVR
  Setup installs, repairs and uninstalls it on the manifest. Logs `audio:` (`[Audio] trace = 1`: every OpenAL/DirectSound
  library load and who asked). Measured: a voice 77 degrees to the right reaches the left ear 0.9 ms later. `[Audio] gainDb`
  (3) makes up OpenAL Soft's quieter mix through its `volume-adjust` (a config the host writes to `%LOCALAPPDATA%\MEVR\openal-soft.ini`
  and names in `ALSOFT_CONF` before loading it) with its limiter on: the same level as the game's own audio, no clipping.
  **On foot too: people near the player and his gun** (research/69 "The audio list", 2026-11-11, offline; [verify] in the
  game): `engine/VoicePlace` takes three lists (`voice_place::Publisher`: the conversation's, whose old `Set(voices, count)` is
  unchanged; `Overheard`; `Gun`) and a voice may be "centred sources only" (the wave's +0x78 after the game's update: 0 is a cue
  the game left in the centre; its own placed sounds stay its mix). `game/SoundPlace` (rule `core/vr/SoundPlace`, unit-tested),
  game mode 0 with the view the player's: every visible BioPawn but the player's within reach named at its head under
  `cw::PlaceVoice` (`[Audio] overheard`, `overheardWithinM` 8 ...; at most 16, those heard in the last 2 s first), and the held
  weapon actor at its drawn muzzle (`[Audio] gun`; the weapon's own `oAudioComponent` is the weapon actor's; which actor owns the
  shot's source is [verify]: **`mevr voices census [s]`** logs every source's owner, cue and whether the game placed it). The
  hook now goes in for every player on foot (`EnsureVoicePlaceHook`). The menu's **Sound** page sets `[Audio] spatial`,
  `gainDb` (the host's: "Applies when the game next starts") and the mod's `overheard`, `gun`. Logs `sound place:`, `voice
  census:`; snapshot `"mod"."soundPlace"`.
  "In sight" for the opening is three lines (`InSight`).
  **A small placement the game repeats is its own** (`cw::Insists`,
  2026-11-10): keep-in-place undoes a jump once; one of at most 1 m that comes back at the same place the next tick is
  accepted (a walk's last step onto its goal was fought 512 times; the summary's `yielded`, which the judge allows for).
  **Moments** (research/69 "A moment in the world"; `worldMoments = walk | carry | log |
  off`, default walk since 2026-11-10: the track's own place for Shepard is asked while its move is withheld,
  `conversation_hooks::MoveTrackPlace`, so he ends where the script has him, walked or carried after
  `worldMomentPatienceS`; a walk-in whose track starts more than 3 s into the cinematic mode is not held and plays on the
  screen; `game/AuthoredMoment`, the view in `game/ConversationWorld`'s `TickMoment`; `mevr moment`): a
  level-script matinee that walks Shepard (the walk to the council) is held in first person in the cinematic game mode (host
  seams: host and mod deploy together), its move of him withheld through `engine/ConversationHooks`' pre-hook on
  `AActor::MoveWithInterpMoveTrack` (0x4B75F0) or followed (carry); a script's teleport within the same space is not cut:
  the place is where he is wanted (it may be what streams the next area in), he walks there or is carried after
  `worldMomentPatienceS`. `moment: a matinee's move track takes Shepard ... : <path>` names the matinee (the track instance's
  path, inside its `SeqAct_Interp`: which of `conversation-sweep.py moments`' 21 it is). After the cinematic switch the view
  waits for a track up to 6 s while the game's camera is still the player's (the script's delays and black screens before its
  matinee: Noveria's scene after the squad falls, 3.3 s), and lets go after 0.25 s once a camera of the scene's own has the view
  (`cw::StepProvisional`); a cut to another composition inside a moment faces Shepard's way there; steps past a jump tick
  after tick are a ride and carry the view (Eden Prime's tram, `cw::IsRideStep`); a moment seen on foot judges its track's first move. The council sequence ran so on the fake headset; its hearing opened as a walk-in 21 m from the
  podium until the rule above made it a cut (2026-11-10). Logs `convo: ... the player walks`, `the player walked
  N m ... people in the way N`; the summary's `playerWalkedM`, `clearHits`. **A moment on foot** (research/69 "A moment on
  foot", 2026-11-11): a matinee whose director track takes the player camera's view target (`Engine.Camera.ViewTarget.Target`
  a camera actor) in game mode 0 while its track walks Shepard (Chellik's bump) is held the same way, from where the player
  stood; the on-foot record never takes such a camera for the player's eyes, and the host's `[NOLETTERBOX]` clear covers game
  mode 0 while the mod's state is published (a `[MEVR]` seam in xr_session.cpp). Logs `moment: on foot the game's camera is a
  matinee's: <actor>`, `moment: a matinee walks Shepard with its own camera on foot`. A conversation shown in the world leaves
  its held place as the place on foot when it ends, and one that ends into the cinematic mode keeps the host armed for 300 ms,
  so a moment straight after it (Benezia's intro) opens in first person from there; a guided walk waits on the mark while a
  track still holds Shepard (research/69 "A moment after a conversation").
- LE1 start and front end on one panel ([research/56](research/56-start-and-front-end.md), `core/vr/PresentationHold`, host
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
- LE1 HUD (Halcyon's renderer, Stereo 2): the game's UI draws go to a body-locked HUD panel quad,
  and a hand reticle on the aim ray replaces the crosshair (`src/plugin/HalcyonOverlays.cpp`,
  [research/15](research/15-hud.md)). Scaleform's non-"over" blend modes (multiply...) go there too,
  through a tint texture the panel's alpha is made from (they used to stay in the eyes: the doubled
  wheel). While the game's weapon or power wheel is up, its part of the UI (`core/vr/WheelCrop`:
  guessed, then measured once per session) is cut out of the HUD panel and shown on a quad of its
  own at the left / right hand ("wheel"). Toggles: `MELEVR.ini` `hudPanel*` / `handReticle*`, our menu's
  HUD & sights and Advanced > HUD placement, or the classic menu's HUD tab; the wheel panel's in `[Squad]`.
  With the hand reticle on, VR gameplay suppresses all registered Reticule panels independently of weapon/ray state (native sniper mode preserved), and the cockpit aim mesh parks and follows the eye owner across possession; `mevr reticles` reports both paths (research/44, 2026-11-07).
- LE1 using things with A ([research/40](research/40-interaction.md), HostServices v21; `[Interact]` in `ASI\LE1MEVR.ini`):
  the game chooses what A uses in `BioPlayerSelection`'s native UpdateSelection (`0xC79D70`) from the player camera's
  `CameraCache.POV` (a cone around its forward, half its FOV, the distance-scaled selection angle, line of sight), which
  follows the body and the stick, not the head. `engine/SelectionGaze` (mod) hooks it and, for that call only, puts the
  head's world place and forward into the POV (put back in `__finally`, journalled; `gaze = 1`). The game's prompt is the
  HUD's target status widget at the top centre (name, action, the A glyph only in use range): `game/Interact` sends the
  selected object's place (above its collision bounds' top, capped) to the host (`setInteractLabel`), and
  `plugin/HalcyonOverlays` cuts the widget's band (`vr::interact::DefaultCrop`: stage x 384..896, y 30..100, or `crop`)
  out of the HUD panel onto a quad at the object, facing the eyes, `labelHeightDeg` (6) tall at any distance (`label = 1`;
  combat targets stay on the HUD unless `combatLabel = 1`). Logs `interact:`, `[MEVR-INTERACT]`; snapshot `"mod"."interact"`,
  a `label` layer.
- LE1 fingers ([research/43](research/43-fingers.md), `core/ik/Fingers`, `game/Fingers`; `[Hands] fingers`, `fingerCurlDeg` 70): first
  person with tracked controllers, each hand's index curls with its trigger and the other fingers with its grip (thumb x 0.35),
  applied in `engine/BonePose` after arm IK (`Request::fingers`, inside its one journalled SpaceBases write). Weapon drawn: the right
  hand keeps the animation's grip but the index lies straight along the frame off the trigger (`Curl::straighten`: the
animated bend taken out of each joint down to 6 degrees, never past straight; a fixed -0.5 curl bent it backward until
2026-11-24) until touched or squeezed; the left hand on the foregrip is
  untouched. **Touch sensors** (research/43 "Touch sensors", 2026-11-04, `[Hands] fingerTouch`): Touch and Index controllers report
  a finger on the trigger and a thumb on the stick/buttons/thumb rest (`core/xr/Input`'s optional `trigger_touch`/`thumb_touch`
  actions, suggested with a fallback without them; `vr::controllers::Hand::triggerTouch[Known]`, `thumbTouch[Known]`, so host and mod
  deploy together; recordings' button bits 6-9): a lifted finger points (on the gun: lies along the frame until touched), a lifted
  thumb is up (open hand, thumbs-up in a fist); rules `ik::fingers::FromController` (unit-tested), eased over 0.08 s. Bones `{Left,Right}{Thumb,Index,Middle,Ring,Pink}Finger[1,2]` under `LeftWrist`/`RightWrist`; the flexion axes are
  measured from the rest pose (palm plane from the knuckles, palm side from the thumb). **Side finding (2026-10-31):
  `BonePose::TakeRequest` never copied `Request::gunShift`** since 24fed58, so the sight assist and the scope pull never reached the
  pose until then. Logs `fingers:`; snapshot `"mod"."fingers"`.
- LE1 HUD pieces ([research/41](research/41-hud-pieces.md), HostServices v22 `setHudPieces`; `core/vr/HudPieces`, `game/HudPieces`,
  host in `HalcyonOverlays`; `[Hud]` in `ASI\LE1MEVR.ini`): the HUD's player status (health/shield arc, squad portraits, medi-gel;
  bottom CENTRE of the HUD) on a quad at the left wrist (`wristStatus`, `wristWidthM` 0.08, `wristOffset` in the left grip's axes),
  and the weapon panel (gun silhouette, heat strip, grenades; bottom left) over the gun's receiver (`gunStatus`, `gunBackM` 0.15,
  `gunUpM` 0.04; the mod publishes the anchor from the aim ray and `sights::GunTop`; raised to the eye, `sights::RaisedWeight`
  over 0.55 and back under 0.35, it leaves the gun for the HUD panel so the sights stay clear: the owner's QA, 2026-11-05,
  "I can't actually see through my iron sights"). Both masked out of the HUD panel (the panel
  shader takes three masks now); the radar and power bar stay. The HUD frame is ~1306 stage px tall and its bottom widgets are
  anchored to the frame's bottom, so the crops are bottom-anchored (`DefaultWristCrop`/`DefaultGunCrop`; `wristCrop`/`gunCrop` by
  hand). Logs `hud pieces:`, `[MEVR-HUD] ... wrist/gun`; snapshot `"mod"."hudPieces"`, layers `wrist`, `gun`.
- LE1 vent ([research/45](research/45-vent.md), `core/ik/Vent`, `game/Vent`; `[Vent]`; a mechanic change, docs/trilogy-design.md's
  change log): weapon drawn, the left grip squeezed in the receiver zone (a box in the gun's frame over and ahead of the right hand,
  `zone*`) of a HOT gun (heat >= `ventMinHeat` 0.3 of `ventMaxHeat` 1.0 [verify the scale: the log says what heat each overheat
  happened at]) then racked back fast (`ventSpeedMS` 1, `ventTravelM` 0.05) and released: `BioWeaponRanged.m_fCurrentHeat = 0`,
  `m_bOverheated = false` (journalled), `DoCoolDownEffect` through ProcessEvent, both hands pulse, `ventCooldownS` 4. Arbitration:
  while the left hand is in a hot gun's receiver zone and no support grip is held, `support_grip` reports the squeeze "away from the
  gun" (`vent::MasksSupportZone`), so it reaches the mod: grenades first, then the vent; a cool gun's receiver is the support grip.
  No game function cools a weapon. Logs `vent:`; snapshot `"mod"."vent"`. **The visible rack** (section 6, 2026-11-04,
  `[Vent] animate`, mod only, [verify]): while the hold lasts a part of the gun's own model (`<type>Part = auto`: pistol
  `Barrel_Upper_front`, assault rifle `Scope`, sniper none; a model without one logs its bone list once) follows the hand
  back along the gun, clamped to `partTravelUnits`, and springs home at the release (`ik::vent::Rack`), written into the
  gun's SpaceBases after its UpdateSkelPose (`engine/bone_pose` weapon-part stage, `BonePose.ventPart`; ForceSkelUpdate if
  the gun isn't posed by itself). `mevr vent heat <f> [hold] | rack [f] [s] | part` test it without controllers,
  `tools/make-rack-recording.py` the whole gesture under a replay with `-Inputs`. Logs `vent: rack:`; snapshot
  `"mod"."vent"."rack"`.
- LE1 game pointer ([research/42](research/42-game-pointer.md), host `plugin/GamePointer`, math `core/vr/GamePointer`; `[Pointer]`):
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
- LE1 galaxy map in the CIC ([research/51](research/51-galaxy-map.md) section 8, HostServices v26; `game/GalaxyMap`,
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
- LE1 game screens in the room ([research/53](research/53-world-screens.md), HostServices v27 `setWorldUi`; `core/vr/WorldUi`,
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
  A `bFullScreen` panel makes the game render that UI world (a blurred
  backdrop stage, its own camera) instead of the level: cleared on our screens while they stand in the room (journalled, put back
  if ours goes down). Shepard's view on foot is held at render time through the galaxy map's `CalcSceneView` seam; one `[MEVR]` seam
  in xr_session.cpp sets Halcyon's `liveWorldGui` while `MevrBridge::WorldUiActive()`. The game's UI goes to the HUD panel, shown as
  the 16:9 stage's part (`DefaultCrop`; the shop's x 0.14..0.86), placed once per opening `distanceM` (0.95) ahead toward what it
  belongs to (the shop: its vendor, the pawn nearest `BioSFHandler_Shop.m_shop`; loot: the container or body its inventory belongs
  to; the minigame: its handler's `m_oDependent`; a screen a use opens: what A would have used) at counter height (`belowM` 0.50), `widthM` 1.20,
  its dark parts at `backdrop` 0.80; the game pointer maps the whole window on its plane (`WholeWindow`). Mode 10 also needs the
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
  with its saved floor reference and scale; the rendered hold carries the corrected base, research/58 section 7);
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
- LE1 omni-tool menu ([research/57](research/57-omni-tool-menu.md), 2026-11-04, the user: "the entire menu system available via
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
- LE1 Mako ([research/44](research/44-mako.md), `game/Mako`; `[Mako]` in `ASI\LE1MEVR.ini`): game mode 1 with a
  `BioVehicleBase` pawn, the right controller's aim ray (or the pistol calibration's line) traced in the world (`Actor.Trace`,
  `aimRangeM` 200) is the aim point: shots through HandAim's `GetAdjustedAimFor` handler (direction from the start the
  `BioVehicleWheeled.GetWeaponStartTraceLocation` post-handler saw), the turret model through the game's own
  `BioVehicleBehaviorBase.SetDesiredTurretAimPoint` (ProcessEvent) at three seams (`turretSeam` bits: the mod's tick, a
  `BioVehicleWheeled.Tick` post-handler, a bone_pose pre-stage rewriting `BioSkelControl_TurretConstrained.DesiredBoneRotation`
  before UpdateSkelPose, journalled `BonePose.makoTurret`); the heartbeat's held/changed counts say which seam the game
  overrides [verify]. The hand reticle shows in mode 1 on a valid mod ray (host, `HalcyonOverlays`); `core/vr/Comfort`'s
  `VehicleMotion` (speed, yaw rate with the 65536 wrap) drives the vignette in the Mako (`vignetteWhen` applies). Halcyon's
  `makoHeadAim = 0` stays. **Riding in the cockpit the head aims** (the owner, 2026-11-18: the hands drive; `[Mako] headAim`):
  the same ray, from the eyes along the gaze, so shots, turret, aiming screen and reticle follow it, unless the **auto-turret
  switch** (the stick base's toggle nearest the pilot, its lever `Joystick_Switch` split off by `detach_controls.py`, flipped by
  a fingertip: `core/vr/CockpitPanel` `Toggle`, `game/CockpitPanel`; `[Mako] autoTurret` its start) gives the turret to the
  gunner; its painted glow turns blue while on (the base's `TurretLamp` element swapped to `Joystick_TurretLamp_On_MIC`, the
  packager's variant from `detached/joystick-base-TurretLamp-on.png`). `mevr cockpit switch [on|off|toggle]`; research/47 "Head
  aim and the auto-turret switch". Logs `mako:`; snapshot `"mod"."mako"`.
- LE1 Mako controls, stage 1 ([research/46](research/46-mako-controls.md), HostServices v23 `setMakoControls`; `core/vr/MakoControls`, `game/MakoControls`;
  `[Mako] controls`): a grabbed throttle lever (left, springs back to neutral when let go: `leverReturns = 1`, the user 2026-11-04; X jump, Y boost) and a stick (right, springs back, trigger machine gun, A cannon,
  thumbstick turret) at the seat, drawn as two flat quads; the values overwrite `Vehicle.Throttle`/`Steering` in a `BioVehicleBase.SetInputs` post-handler.
  **The stick tilts** (2026-11-03, research/47 "The stick tilts"): the hand's travel from the grab as a tilt; left/right steer; while the jump jets (`bJumpJetsOn`)
  fire, the tilt tips the Mako's rigid body (forward/back `thrusterPitchDeg` 20, left/right `thrusterRollDeg` 15, since 2026-11-04; the
  jets push along its up, so it drifts that way: a full tilt gains 15.5 m/s forward or 11-13 m/s sideways per burst, measured; the
  sideways tilt doesn't steer then, or the driven track turns the Mako 90 degrees; the booster is the game's own; each burst logged
  with the speed it gained, research/47 "Flying on the jets"); their fuel is partly given back while they fire
  (`thrusterBurnScale` 0.4: 2.5x as long; LE1's jets have 0.7 s); `stickTwist = 1` is stage 1's twist. The tilt steers up to `tiltSteerMax` (0.5), the twist adds to it and alone spins the Mako on the spot at
  zero throttle, and the cockpit's grip model turns with it about its tilted axis (`Output::twistShownDeg`, 2026-11-05) (`spinRateDeg`; the body's turn axes measured: research/47 "Which way the body turns"); the jump is only the lever's X. `mevr vehicle jets <s>`
  fires them for tests, `mevr vehicle angvel [body] X Y Z` measures the body's turn.
  **Reaching the Mako without a save** (research/47 "Reaching the Mako"): `tools/mako-start.ps1` (`open BIOA_UNC20`, then `mevr vehicle party`:
  the squad screen's own `FinalizeParty`, after which the level's rover drop makes the Mako the pawn, game mode 1). Never `mevr vehicle enter`
  before the drop. The controls haven't been grabbed in the game yet (the fake headset's controllers aren't tracked).
- LE1 cockpit, in progress ([research/47](research/47-cockpit-in-game.md); `game/CockpitProbe`, `mevr cockpit ...`, `mevr vehicle ...`, inert until called): `tools/cockpit`
  splits, decimates (`game_ready.py`: the packager prefers `concept/assets/game-ready/` made from the current models, `--raw` skips it) and packages our models
  (`concept/`, gitignored except `assets/game-ready/` and the packager's source models, in git on Git LFS since 2026-11-03: MIT, generated on the owner's paid Tripo plan, `NOTICE.md`; the whole procedure is the `tripo-game-ready` skill; `hull_assemble.py` builds the hull: a clean shell modelled to the messy
  Tripo template's shape and the side panes' frame, open framed windows, the roof on the panes' caps, swept profiles from
  `hull_shapes.py` and a baked texture of its own, the Tripo parts placed in it and made game-ready, packaged as four `Hull_*`
  meshes on the hull's origin, [research/48](research/48-hull-assembly.md)) with the Legendary Explorer nightly in `mod-manager/`; the package goes in `CookedPCConsole` with
  a `PCConsoleTOC.bin` entry (undo in `%LOCALAPPDATA%/MEVR/cockpit-install/UNDO.txt`). A scene capture nests inside the eye's render command: `RenderLevers` hooks `0x742C80` and
  `0x773D30` so it takes no eye index and its final post pass binds its own target. Set `bUpdateMatrices` false or `SetView` is overwritten by the actor's transform.
  `TextureRenderTarget2D.Create` takes only formats 2, 3 and 9. **Riding in the Mako** (`mevr cockpit ride`,
  research/47 "Riding in the Mako"): a `Camera.UpdateCamera` post-handler keeps the game's chase POV for the console's screen, puts the parts in the
  vehicle's full frame and moves `CameraCache.POV` to the cockpit's eye (minus the head's offset when the ride began: the seat), the Mako's
  components `bOwnerNoSee`. `tools/make-drive-recording.py` drives the Mako by replay on the fake headset. An enum value with a numeric suffix goes in a package as the name and
  the suffix plus one (`TEXTUREGROUP_Environment`, 1025), or the game reads past the enum's end (`LODGroup 27`: one mip resident, the model one colour). The parts are placed by writing `Location`/`Rotation` and flushing.
  **In the Mako by itself** (`[Cockpit]`, research/47 "The cockpit by itself"): entering runs `ASI\cockpit\cockpit.txt` (`tools/cockpit/place.py
  --script`), leaving parks it. **`[Game] pauseUnfocused = 0`** (`game/FocusPause`, the default since 2026-11-05) undoes ME1's freeze while the window has no focus
  (`bPlayersOnly`; it also refused the Mako's exit); the pad reaches the game only with focus, the cockpit's controls without.
  **Shepard in the seat** (`[Cockpit] seated`, research/47 "Shepard in the seat"): the script's `seat` line; the driver (hidden by the game
  at the vehicle's origin) is shown eyes-only (`bOnlyOwnerSee`, owned by the vehicle), its head's meshes hidden, lit by the vehicle's light
  environment (its own drew it black), its hips put on the H-point each camera update (slid back until the head bone is 0.10 m behind
  the eye); `arm_ik::DriveSeated` poses the legs (two-bone IK, `ik::FindLegChain`, a knee pole) and the hands (controllers; a held
  control's hand closed on the handle's axis, `seat ... axes` from `place.py`'s measure of the models, the fist's middle on the grip:
  research/47 "The hands on the handles"). With the cockpit up the controls grab at the models (`cockpit_probe::ControlSeat`) and
  stage 1's flat lever and dial are hidden.
  **The repair button and the extraction lever** (research/48 section 27; `tools/cockpit/panel_controls.py`, `game/CockpitPanel`,
  rules in `core/vr/CockpitPanel`, unit-tested): the script's `panel` line (place.py from the manifest's `panels`); a fingertip
  pushes the button on the right desk shelf, held 2 s it calls `SFXGameModeVehicle.RepairVehicle`; a grip pulls the overhead handle
  down (5 cm of the hand's travel along the cabin's down swing it its 10 degrees, as its arrows point; it took a push up until
  2026-11-05), held at the end it calls `LeaveWorld` (the game's own functions on the game thread, never the pad); the ring's nine lamps
  show the hull's health (`Light_*_MIC` swapped onto `Repair_Base`'s elements). While a hand works them (or the right hand is at the
  handle) the gunner keeps the turret, at once (`mako_gunner::Hands::busy`; the user: "the aim should remain in auto mode").
  Pressed while the repair can't run (the vehicle's `VehicleRepair` power: `IsRequiredResourceAvailable`, `m_fCooldownRemaining`)
  the plate's squares are solid red with no omni-gel and flash red every 1.2 s while it cools down; no hold, no call. **The
  repair is also the left thumbstick's click while the left hand holds the throttle lever** (the user, 2026-11-05: the button
  was too far away), cockpit or not, at once (`cp::ThrottleClick`; a refusal shows on the squares 2.4 s, two buzzes; L3 is
  unbound in the vehicle mode); `mevr cockpit panel throttle`. Shepard's
  hand closes on the held handle's bar as it swings (`CurrentSeat`'s held control) and points its index at the cap it presses.
  `mevr cockpit panel [repair|extract|ask]`; log `cockpit panel:`; snapshot `"cockpitProbe"."panel"`.
  **Hazard lights** (research/47 "Hazard lights", 2026-11-04; `[Cockpit] hazard`, `hazardBelow` 0.30, `hazardPeriodS`, `hazardWash`):
  with the hull's health (the vehicle behavior's `GetHealthAndShieldsScaled`) low, every cockpit element showing a package instance
  (not glass or screens) gets ours over `ProcBuildingSimpleMaterial` with a red render target as `LightTexture` and a beacon's
  `LightmapBrightness` each tick (rules `core/vr/CockpitHazard`, unit-tested); own materials back when repaired. `mevr cockpit hazard
  [on|off|auto|health <f>]`; log `cockpit hazard:`.
  **The cannon over the cabin** (research/47, 2026-11-04; `[Cockpit] showTurret`): the cockpit's eye sits under the Mako's turret
  (`place.py`'s ride `0 1.0 0.25`; at 0.8 it was inside it), the turret's five meshes (hung on `Turret_Mount_*`) stay in view while
  riding, and the shots start at the firing gun's `GetMuzzleLoc` (`Mako.cpp`'s start-trace handler; the game's start was the camera's,
  in front of the face). `mevr vehicle guns` and `fire [cannon|mg] [s]` measure it.
  **The gunner** (research/47 "The gunner", 2026-11-04; `core/vr/MakoGunner`, `game/MakoGunner`; `[Mako] gunner*`): riding, a
  squadmate aims the turret at the nearest visible hostile (the driver's `IsHostile`, `FastTrace` from the muzzle, dormant pawns
  skipped) and fires the machine gun in bursts and the cannon at heavy targets or crowds (`gunnerCrowd` 3 within
  `gunnerCrowdRadiusM` 6); the stick's thumbstick or the free right hand aiming (finger on the trigger, ray out the front) takes it
  at once, back after `gunnerHandbackS` 3. `mevr gunner [wake <n>]`; log `mako gunner:`; snapshot `"mod"."makoGunner"`.
- LE1 life-size stereo ([research/30](research/30-metric-stereo.md), `MELEVR.ini sfr2Metric`, on in our deploy):
  each Stereo 2 pass renders from its eye's real place (`xrLocateViews`, at the view's units per metre: Halcyon's
  50 x lean gain, life-size at 100), no convergence shift, swap ignored (pass 0 = left). In gameplay with the HUD
  panel taking the UI (mode 2) the GPU matrix gets each eye's own off-centre frustum and the submit declares it;
  the CPU matrices (culling, Umbra, HUD markers) keep Halcyon's symmetric window. Where UI is in the eye images
  (VR cine, panel off) it stays on the symmetric window (mode 1). Upstream's swap-on convergence was divergent
  (1.27 deg per eye: far things beyond infinity, a pistol at 0.5 m read at 0.68 m). Mode 2 misplaces what the CPU
  projects through the symmetric window (the sun's sprite and glare: in one eye only near the edges, research/37
  2026-10-25 18:22), the same with two Draws as with one. Plan and logs
  `plugin/MetricStereo` (`[MEVR-STEREO]`), math `core/vr/MetricStereo` (unit-tested), render seams `render_hook`
  `SetSfrMetric` / records by head-look arm; snapshot `"stereo"`; `sfr2MetricDepth` ("Extra depth"),
  `sfr2MetricEyeFrustum = 0` for mode 1 only; `tools/stereo-check.py` measures far-scenery disparity.
- LE1 colour per headset ([research/27](research/27-colour.md)): brightness and RGB gains, contrast,
  saturation, mid-tones (gamma) and black level, all on sRGB-ENCODED values, plus a ±0.5-step triangular
  dither (`core/vr/Colour`, unit-tested; `tools/colour-preview` checks the shader against the CPU reference:
  ctest `mevr-colour-shader`). It goes on the world eye images (the end of Halcyon's eye blit shader:
  `[MEVR] colour` seams, `MevrBridge::EyeColour*`, variants compiled from its source with our prelude) and
  the game's UI (HUD and wheel panels), not on our own quads or Halcyon's menu. Neutral is today's path
  exactly (Halcyon's own bytecode, its raw copy); when on, a same-size eye takes the blit instead of the
  raw copy. The headset (`xrGetInstanceProperties` runtime, `xrGetSystemProperties` system; the user's PS
  VR2 is `SteamVR/OpenXR : playstation_vr2`) picks the profile Auto means: "quest" for streamed Quests,
  "neutral" otherwise. `[Colour]` / `[Colour.<headset>]` in `ASI\LE1MEVR.ini` (`plugin/Colour`): `profile =
  auto|neutral|quest|vivid|custom`, the custom values per headset, `compare`, `dither`; our menu's Display
  page (and the VR hands tab's Colour section) edits them live; holding A there is `colour::HoldCompare()`. Log
  `[MEVR-COLOUR]` / `colour:` (the GPU cost every 10 s); snapshots show the corrected picture (`"colour"`).
  **HDR tonemap** (research/27 section 7b, 2026-10-23): with the game in its HDR range
  (`tools/vr-game-settings.ps1 -Hdr`: `[HDR] DesiredRange = DynamicRange_HDR10_Float`, a float scRGB backbuffer;
  `-Sdr` back), Halcyon's blit maps the scene's paper white to 1.0 and `[Colour] tonemap = aces | hable |
  reinhard` (`exposure` stops, `white`) takes the place of its per-pixel clip (`MEVR_TONE` in `ToEye`, the
  `[MEVR]` seam; `clip` = Halcyon's own). An 8-bit source never gets a curve. No headset we have takes HDR
  output (the PS VR2's PC adapter has none): the gain is the gradation above paper white, not brightness. The game
  makes the float backbuffer only where the display answers HDR-capable (`IDXGIOutput6::GetDesc1`'s colour space;
  windowed, an HDR range falls back to SDR otherwise), which is Windows HDR on for the monitor the game window sits
  on; **`[Colour] hdrDisplay = 1`** (research/27 section 7c, 2026-10-25) answers HDR10 for an SDR display instead (a
  `[MEVR]` seam on the output vtable Halcyon's `d3d_capture` already patches, slot 27, `MevrBridge::HdrDisplayDesc`;
  log `hdr display:`), so the float backbuffer comes with Windows HDR off: the same frame as with the Windows switch,
  nothing measurable on the GPU, one Draw healthy on it, the flat window on the monitor a normal picture. ACES gives a
  warmer, deeper, unclipped frame against the game's SDR tonemap. `hdrDisplay = 0` passes the display's own answer
  through; **`-1`, the default since 2026-11-14 (as ME2's), answers SDR for an HDR display**, so with Windows HDR on the
  game keeps its 8-bit frame whatever `DesiredRange` says (the owner: players with HDR monitors had trouble launching ME1;
  an old file's `0` moves to -1 once, `hdrDisplayMoved`; gotchas/windows-hdr-desktop). **The curve is applied hue-preserving** (research/27 section 7d, 2026-10-26): on the pixel's
  largest channel with the pixel scaled by the ratio (`[Colour] toneHue`, 1; 0 per channel as before), a path to white
  for pixels far above the curve (`toneDesat`, 0.15: the sun white, not pink), and the scene's chroma scaled before
  the curve (`toneSat`, 0.7: the game's own SDR pass's saturation at Eden Prime, measured; 1 the scene's), because the
  per-channel ACES fit turned the frame's oranges red at saturation 0.77 and the float frame is more saturated than
  the game's SDR pass leaves it. **Verdict at the same pose (research/27 section 7d): the game's own SDR pass keeps
  more gradation at both ends** (the sky at the sun 50,000 distinct colours against 19,000, the darkest patch 5,900
  against 400 with 9% black) and carries the artists' grade; the float path is not an improvement over it until it
  carries the game's own toe and grade. `hdrDisplay = -1` (or 0 with Windows HDR off) is the game's SDR pass.
- LE1 eye upscale ([research/32](research/32-ue3-vr-performance.md), `[Upscale]` in `ASI\LE1MEVR.ini`, `method = fsr` by default
  since 2026-11-05 with the render target at 0.85 of the eye; before that off by
  default): with `method = fsr` and the stereo target below the headset's eye size (`tools/vr-game-settings.ps1
  -Scale 0.75`, or the main menu's Display > Headset × 0.75 / × 0.85 and Upscale > FSR), Halcyon's eye blit scales each 8-bit eye up with FSR 1 (EASU into an intermediate, RCAS into the
  eye, the colour correction at the end; `sharpness` 0..1, 0.5 by default since 2026-11-23, `denoise` RCAS's own option, both rows
  in Advanced > Performance: research/87) instead of its bilinear fill: seam `[MEVR] upscale` in
  `BlitTextureToEyeWithFill`, `MevrBridge::EyeUpscale` in `plugin/Upscale`, the math and shader text in
  `core/vr/Upscale` (unit-tested), AMD's MIT headers in `external/fsr1` embedded at build time. Offline look and
  check: `mevr-upscale-preview` (PNGs; `--check` is ctest `mevr-upscale-shader`; `--bench` times an eye). Log
  `upscale:`; the probe JSON's `"upscale"`. **One eye-image pipeline on all three games** (2026-11-16, lane EY,
  [research/27](research/27-colour.md) section 9): the sequels' `plugin/EyeCopy` runs the same colour, dither, tonemap and
  FSR code with the same `[Colour]`/`[Upscale]` keys and defaults, and the common seam `MevrSeams::EyeImageSize` makes
  their eye images the headset's size when FSR is on (else the backbuffer's, a raw copy); one `hdrDisplay` policy
  (`hdr_display::Answer`). LE1 still reaches the shared code through its own blit seams (section 9.3 says how to move it).
- LE1 performance modes ([research/60](research/60-performance-modes.md), 2026-11-06, the owner: "better performance modes in
  our settings"; `core/vr/PerformanceModes`, unit-tested; `plugin/MainMenuSettings`): Display's **Performance** row, Quality /
  Balanced / Performance, each a bundle measured at Eden Prime's heavy cells: the render resolution chip (headset, × 0.85,
  × 0.75; a restart applies it, the row's note says when one waits), `[Upscale] method`, `[Performance] minScreenRadiusPx`,
  `[SystemSettings] FoliageDrawRadiusMultiplier`, `DynamicShadows`, `AmbientOcclusion` (live within a second). **Balanced is
  the shipped defaults** (a fresh install reads as Balanced; keep the two in step when a default changes). Any bundled value
  set by hand shows **Custom** (a shown-only chip) with what differs from the nearest mode. Advanced > Performance has each
  lever as its own row, FSR sharpness (no mode's), and Halcyon's fixed sizes (the ladder, relabelled by width). Motion blur is
  never a mode's. A mode writes every bundled key; an old file's `minScreenRadiusTenths` (read first by RenderLevers) is
  emptied. Log `main menu: performance mode ...`; offline look `mevr-menu-preview`'s `section-display-perf-*.png`,
  `advanced-perf.png`. **Scripted menu tests:** `tools/make-menu-recording.py` writes a replay whose right ray clicks document
  points (open the menu with its key: the both-sticks hold counts only live controllers; wait a few seconds after a scroll,
  RmlUi's smooth scroll keeps moving; needs main's 303238d, else Halcyon's low-level hooks eat the desktop's input).
- LE1 gun sights ([research/21](research/21-sights-and-scopes.md), HostServices v13): a collimated red
  dot / holo per gun (a quad 50 m out along the sight line, `eyeVisibility` = the eye looking through the
  window) and a 4x picture-in-picture scope on the sniper rifle (a disc at the eyepiece for the aiming
  eye, magnifying the OTHER eye's image, copied as Halcyon releases it: `testloop::SetReleaseTap`). Since
  2026-10-25 a **virtual eyepiece** (research/21 section 13): with the eye up to `[Sights] scopeMaxM` (0.70 m)
  behind it the picture looks `scopeFieldDeg` (22) across, the zoom true across it, a dark rim, a shadow crescent
  at `scopeEyeBoxM` (0.05 m) off the line (`vr::sights::VirtualView`; `scopeFieldDeg = 0`: the old 2 cm lens; log
  `sights: the scope's picture was up N frames: ...`; the Sight struct grew: host and mod deploy together). Since
  2026-10-27 **scopes are pulled to the eye** (research/21 section 14, mod only): raised, a scoped gun slides back along its
  line (the assist's weights and spring, at most `[Sights] scopePullMaxM` 0.15) until the model's eyepiece is
  `scopeReliefM` (0.12 m; never inside the near plane, `LocalPlayer.NearClipPlane` 10 units, + 2 cm) from the aiming eye,
  and the picture is that eyepiece seen from there (`<type>Lens`, gun units); `<type>Hide` bones (sniper `Scope_Lens`, its
  glow [verify]) are hidden while the picture is up (`game/scope_parts`: HideBone through ProcessEvent, shown again on a
  switch, holster or unload; the gun's materials logged once per model). Since 2026-10-27 (later) **a scope's picture
  only while aiming down the sight** (research/21 section 15, mod only; `core/vr/Ads`, Overlord's ADS, GPL-3.0): Overlord's
  corridor (the centre eye 0.15-1.5 m behind the muzzle, 9 cm beside the bore, -2.5/+16 cm, 30 degrees; exit 0.10-1.7,
  13 cm, -6/+22, 40), 100 ms dwell each way, plus our reach (the eye within `[Sights] adsReachM` 0.55 m of the sight, `adsReachExitM` 0.80
  to leave; since 2026-11-06, research/21 section 19: a gun pulled into the shoulder pushes the scope away up to `scopeAdsPushM` 0.15 so the
  eyepiece stays the relief ahead, the lens part hides whenever the gun is raised, a red dot shows to an eye up to 8 cm past its window, and
  Halcyon's crosshair hide acts through the kept handler on any game-thread event; section 20: a rifle or shotgun with the
  right grip in the calibrated shoulder zone and the head along the barrel, `vr::ads::AtShoulder`, `[Sights] shoulderAds`,
  is ADS and fully raised at once, flag `kShouldered` widens the host's dot box to 0.10 m; section 21: raised (`kRaised`) the
  same box, and the dot is kept inside its window, `vr::sights::ReticleInWindow`; section 22: raised, the nearer eye gets the
  dot however far off the line, `vr::sights::NearestEye`, and the ring shows only raised or with a dot), all on the gun WITHOUT the assist's move; below ADS the mod publishes no scope (kind None: no picture, the
  model's own lens, no scope capture), `scopeMaxM` only with `ads = 0`. The assist's 10-degree cone is gone: Overlord's
  continuous approach weight (angle 5-45 degrees, smooth corridor edges) x distance weight drives the sideways move (dots
  and holos at most `assistDotMaxM` 0.03) and the pull (dot none, holo 5 cm, scope under 3x 10 cm, scopes
  `scopePullMaxM`; under ADS `scopeAdsPullMaxM` 0.35 with Overlord's thermal spring, 24/s, 0.9 m/s, so the eye reaches the
  relief). Logs `sights: ADS on/off (...)`; snapshot `sights.ads`. The assault rifle is a red dot again (`scope 1.5`, the
  day-old migrated value, back to `dot` once; marker `ads`). The
  mod places them (`game/sights`, `[Sights]` in `ASI\LE1MEVR.ini`); the host draws them
  (`src/plugin/SightLayers.cpp`, pictures and shader in `SightPictures.cpp`; offline look:
  `mevr-sight-preview`). Scoped shots get the zoomed aim error via a `GetPlayerAimError` post-handler
  (`bIsZoomed` set for one native call only: never set it where the camera can see it, research/18).
  Alignment assist (research/21 section 8): raised to the face, the gun slides so the sight line runs
  through the aiming eye (`vr::sights::AssistTarget`/`AssistSpring`, `[Sights] assist*`, arm IK's
  `Request::gunShift`, measured without its own shift); hands within `[Hands] reachNearFaceM` of the eyes
  aren't reach-scaled by the arm-length calibration. The dot shows to one eye, the nearest within `[Sights] eyeBox`
  of the window. Shots converge on what the sight line hits (`Actor.Trace` each tick, `[Sights] converge`, log
  `hand aim: shot N:`). The sight sits on the model: a bone named for a sight (`vr::sights::SightBone`; a scope's
  eyepiece `Scope_Eye` before its front lens), followed live in the world every tick (`weapon::BoneWorld`: ME1's guns
  unfold for a second after a draw, and the first tick's model isn't aimed yet), with its side offset; else the
  height from the bones' top (`vr::sights::ModelTop`; the mesh bounds are a loose 15-22-unit box), re-read every
  0.25 s. Log `sights: the <gun>'s sight sits on its '<bone>' bone: ...`. Long guns without a rifle calibration borrow the pistol's grip
  frame. **Our quads are metric; Halcyon's Stereo 2 isn't** (research/21 section 9: eyes rendered `sfr2HalfEyeUU`
  from the midpoint, each image moved 1.27 degrees outward at submit by `sfr2Convergence` with swap-eyes): the fix is
  a metric stereo mode in Halcyon (a separate job), not per-eye corrections of our quads. **The game's own optics** (research/21
  section 16, 2026-11-03): the player's guns are 8 meshes (a and b per type); the rifles' measured eyepieces and housings
  (`vr::sights::OpticFor`: SNPa's glass is 13.5 units behind `Scope_Eye`, behind the grip), `<type>Lens`/`<type>Hide = auto`;
  the held weapon's magnifications from its `Stats.AimModes` (`sniperRifle = scope auto`: 3.5x, 7.0x; a right-stick flick under
  ADS steps them, `zoomStick`); `reticle = game`: the game's sniper view (the mod publishes `GUI_SF_HUD.Reticule_I4E/I4C/I41`'s
  resources in the sight; the host composes two layers once, `SightLayers` PrepareArt, layout `vr::scope_art` from
  `tools/scope-art.py`; the duplex if not found). **It can't load** (the game frees those textures, research/21 section 16),
  so **`reticle = duplex` is the default** since 2026-11-04 (the owner; an old file's `game` is kept and falls back to it).
  The sight struct grew: host and mod deploy together. **A red dot on the game's solid housing is seen through** (research/21
  section 17, 2026-11-05; the assault rifles' boxes, `[Sights] dotWindow`): the mod sets `kWindow` (a `flags` bit, no size change)
  and the host draws, for the dot's eye and behind its ring and dot, the other eye's image at 1x on a disc at the window
  (`sv::WindowView`, the scope shader's window style, the eye copy; not the capture: its grade would show). Dots no longer slide
  toward the eye (`assistDotMaxM` 0; 0.03 migrated once, marker `dotWindow`: the slide toggled at the corridor's edge while the
  eye already sat on the line), and the dot's eye survives a 120 ms dropout (`sv::EyeHold`). Log `[MEVR-SIGHT] first window`,
  `sights: the dot's window was up`; snapshot `sights.window`. **The sight takes one swapchain** (research/21 section 18; SteamVR
  holds 16 a session, `mevr-swapchain-probe`): the picture at the image's origin, the reticle and ring beside it, each quad by
  `imageRect` (the three of them refused on 2026-11-06 left the player with no dot or scope all session).
- LE1 scope capture ([research/39](research/39-scope-capture.md), HostServices v20; **on by default since 2026-11-04**,
  `[Sights] scopeCapture = 1`, an old file's 0 moved once (marker `scopeCapturePost`); measured in research/39 section 12: the
  render thread +0.5 ms in a light scene, no GPU cost visible, the picture as sharp as the display instead of 2.2x below it;
  **known issue, kept for now (the user):** the player's post chain adds a black speckle in dark areas, `scopeCapturePost = 0`
  removes it and the grade; README's known issues): the scope's picture from a real zoomed render instead of the other
  eye's image enlarged. The mod (`game/ScopeCapture`, hot-reloaded) spawns a `SceneCapture2DActor` (Actor.Spawn on the
  player controller; the class's `bStatic`/`bNoDelete` defaults cleared for the call if set) with a
  `TextureRenderTarget2D` of its own (`Create` on its default object; `scopeCaptureSize` 1024, FloatRGB), the update
  skips off, the player's post-process chain, `FrameRate` `scopeCaptureRate` (150: once a frame under Halcyon's two Draws,
  whichever clock the engine compares); enabled only while an eye is behind a scope (the host's `sightView` bits, held 0.5
  s), pointed along the sight line each tick (`SetView` then `ForceUpdateComponents`, the field `2 atan(1.25 tan(11
  deg) / zoom)`, the near plane 20 units past the muzzle), destroyed at shutdown, forgotten on a level change. It renders
  through `FSceneRenderer::Render` before the eye render, into its own target, so RenderLevers runs it with index -1 (a
  "capture" in the levers line). The host (`plugin/ScopeCaptureSource`) finds the render target's ID3D11Texture2D behind
  `UTexture.Resource` by a guarded search (vtable in d3d11.dll, QueryInterface, the size; the target's own sits behind an
  unaligned pointer, `+0xA0 -> +0x8`, found by the walk for objects of a texture's class, `NoteDevice`), keeps a
  reference, and SightLayers samples it with the pose the presented Draw rendered (`[MEVR]` seams `NoteDrawArm` at the
  pair-arm latch in `render_hook.cpp` and `OverlayFrame::pairArm` in `xr_session.cpp`), else the eye copy as before; the
  reticle stays collimated. Logs `scope capture:`, `scope capture source:`; snapshots `"mod"."scopeCapture"`,
  `"sights"."pictureSource"`/`"capture"`; offline `mevr-sight-preview`'s `scope-capture-*.png`.
- Squad weapons, every game ([docs/squad-weapons-design.md](docs/squad-weapons-design.md), research/19
  sections 9-11 and 13): **the left trigger is only ever the game's own weapon wheel**, whatever the left hand does
  (the owner, 2026-11-18: "just remove the custom menu and just always default to the classic menu"; our drawn menu,
  `[Squad] style = custom`, `plugin/SquadPanel`, `gamepad::kFlagSquadMenu` and the sequels' paged menu are gone; an old
  file's `style = custom` moves to native once, logged `hands: [Squad] style custom -> native (moved once)`). Who a pull
  is: `squad_menu::RouteTrigger` (unit-tested, `tests/Main.cpp` `TestTriggerRoute`), decided per pull
  (`squad_menu::OwnTrigger`). **ME1, on foot and in the wheels, the left hand off the gun: the squad's**
  (`[Controls] leftTrigger = lb`, HostServices v12): the GAME's weapon wheel opened at once
  (`SFXGameModeDefault.EnterWeaponWheel` through ProcessEvent; it pauses the game itself), shown at the left hand
  (`plugin/WheelPanel`); the right stick steers it (`gamepad::kFlagNativeWheel`: the stick reaches the game once
  centred), letting go sends A for the highlighted entry and then `ExitWeaponWheel`; pointing preselects through the
  HUD's kept stick angle (`BioSFHandler_HUD.nLastAngle`); the game sees no LB from the trigger (no 0.3 s hold, no tap's
  `TrySwapWeapon`). A wheel nobody holds is taken over (`wheel::Step::adopted`): one that opens after the 0.6 s timeout
  (within 10 s), or any weapon wheel up at a new pull, so letting go closes it. Shepard's weapon is put back after a
  holstered wheel only when the game drew it (not while holsters refuse the game's draws, nor after a holster draw
  since). **Everywhere else the pull is the game's own LB, whose hold opens the same wheel**: ME2 and ME3 always (their
  wheels are other UIs the mod can't open, steer or preselect; Halcyon's ME3 renderer knows its wheel by LB held), ME1
  with both hands on the gun (since 2026-11-15), the Mako (boost), menus; log `squad: left trigger pulled: the game's
  own LB (...)`. **The left grip never opens it** (since 2026-10-22): it's only the support grip (grab zone: a capsule
  along the gun, `ik::MakeSupportZone`, `[Controls] supportZone`; the grab's line captured, `ik::CapturedSpan`) and
  grenades. On the sequels `game/SquadWeapons` reads the squad (each henchman's inventory chain) for squad context,
  orders and voice, and `GiveWeapon` switches a squadmate's weapon with `BioPlayerController.OrderWeaponSwitch`
  (`game/Le2SquadWeapons.inc`). `core/vr/SquadMenu` is the shared, unit-tested part (the routing, the pointing, the
  native ring's tables in `squad_menu::wheel`). Settings: `[Squad]` in our settings file. HostServices v11's
  `setSquadMenu` slot is retired (kept for the layout, served null); flag bit 64 too.
- LE1 squad context ([research/54](research/54-voice-squad-commands.md), the voice and gesture squad orders' world; `core/vr/SquadContext`, unit-tested; `game/SquadContext`; `[SquadContext]` in `ASI\LE1MEVR.ini`): on foot the mod reads the scene every 0.25 s (the party with powers and cooldowns from `m_powers`, the living hostiles from the pawn list with a type word, the gun's sight-line hit and the gaze selection) and keeps a 4 s history of the head's and the hands' rays; the hostiles are clustered into groups whose E-ids stay through an encounter, each with egocentric words (left/ahead/right, near/mid/far, above/level/below, nearest, leftmost, biggest), "those" is resolved at the word's time from the history, and every order (a gesture, a spoken "name, power", a model's line `G|SR|-|attack|PT1`) becomes one `Action` validated against the scene. **Landmarks** (research/54 "Landmarks", 2026-11-05 evening): the level's own cover (`Engine.CoverLink` slots within `[SquadContext] landmarkRangeM` 25 m, read every 2 s) are `L<id>` lines with the groups' words; "get behind that crate", "take cover behind the wall on the left", "the nearest cover" are a hold at the slot on the cover's far side from the nearest group (`LandmarkPoint`; the rays score cover beside groups, so a look or a point picks one; an attack on cover is refused); every piece is "cover" until the mesh words are learned [verify]; `tests/LandmarkTests.cpp`. **The flat orders by gesture were removed 2026-11-18, every game** (the owner, after ME2's squad walked off on stray left-grip squeezes: "since we have our dedicated system of squad control I don't see why we'd want to support any other method"; the squad moves by the B arc below, voice and `mevr order`; `game/SquadOrders` still reads the left aim ray for the voice orders' "there"; `core/vr/SquadGesture` keeps only the pointer's types and its old tests). What it was: a LEFT grip squeeze that no other feature claimed (away from the gun's support zone, the grenade slot and a hot receiver) points an order with the left aim ray; letting go on an enemy group = attack, on the ground past `followWithinM` = move there, near Shepard, on a squadmate or on nothing = follow; the squadmate pointed at when the squeeze began gets it alone. The one dispatcher turns any validated `Action` into `BioPlayerController.QuickCommandAttackTarget(iSquadMember, pTarget)` / a move = the HOLD formation at the point plus the squadmate's AI `PushMoveToPoint` (since 2026-11-05 evening, the placement's way: `QuickCommandMoveTo` ignores the point in VR, 30 m along the head's facing whatever the controller's `Rotation` says; `holdFormation = 0` keeps the old call), held until it's calm, relieved or "stay there" / `QuickCommandFollowPlayer(iSquadMember)`; powers through `SquadOrderUsePower` + `ApplyTacticalOrders` (or the AI's `AddUsePower`, `powerRoute`). `mevr order ALL|-|-|attack|E1` gives a line through it. **The rule parser** (`core/vr/SquadParser`, unit-tested): a transcript becomes one `Action` per clause in a millisecond (fuzzy present names and their aliases, `squad_context::KnownAliases`: surnames, short forms, ranks, "Vakarian"/"Ash"/"Chief"; words under four letters only said exactly, the roster's power words, everyday order verbs, deictics as `PT n` with word positions, descriptions against the groups' words, AIM/GAZE/OTHER/LAST, corrections, cancels) with a confidence and the unresolved words a model would take over; `mevr say <words>` runs it against the live scene and dispatches (the typed stand-in for speech; below `[SquadOrders] minConfidence` it refuses and says what was unresolved). **Standing orders** (`core/vr/SquadStanding`, unit-tested; `[SquadOrders] standing`): a hold or an attack is kept per squadmate and re-asserted through the game's orders (back to the point when they drift past `holdRadiusM`, the group again every `reassertS`), ends when it's calm (`calmS` after the last hostile near the point and the last combat; then they follow unless "stay there"), when the group is gone, or "until I say so", and is given up with a follow when hurt (`retreatHealth`) or overwhelmed (`overwhelmCount` within 8 m) unless "no matter what"; follow/regroup and "belay that" drop them. A hold is the game's own HOLD formation (`SetMemberHoldPosition` + `SetSquadFollowFormation(HOLD, force, member)`, read back with `GetMemberFormation`; `holdFormation = 0` keeps the re-asserted move), released by the follow order. A retreat (hurt or overwhelmed) is a hold at cover between them and the threat (`core/vr/SquadRetreat`: a point `retreatM` back toward Shepard and away from the hostiles, the nearest `Engine.CoverLink` slot behind them within `coverSearchM`; `retreatToCover = 0` falls back to a follow). The parser also splits clauses at a squadmate's name (a vocative) and knows "target" and "support/cover/back up X" (X's standing target, else her point, else her last target, else her side); an equip dispatches through `squad_weapons::GiveWeapon`, and a weapon named with an order is equipped first ("sniper, those on the bridge"; "your sniper" is the gun, "that sniper" the enemy, 2026-11-09); the recognizer's past tenses and "-ing" forms ("rushed", "switched to", "took them out") match through `Lemmas`/`SameWord`, "yeah"/"mm" are stop words, and the key terms carry the powers' real names (research/54 "The recognizer's spelling", 2026-11-09). **The corpus** (`tests/SquadPhrasings.cpp`, run by `mevr-tests`): 196 lines a player would say, each with the line it must become or the reason it's refused; 173 of 173 orders parse as said, 18 of 18 pieces of talk and impossible orders ("hold fire", "medi-gel") are refused by name, 5 known gaps on record (research/54 "The corpus"); the parser knows phrasal verbs ("take them out"), directions (`Target::Direction`: "go left" is a point 8 m that way, never the group there), the implied owner of a power ("throw them" is Wrex), "stay on him" (attack) against "stay on the bridge" (hold), bare "cover the door" (a hold), two named squadmates (both), talk split into its own clause. LE1's squadmates voice only the follow order (`EBioSoundSetType.GiveCommandFollow`; attack and move sets are UNUSED), so re-asserted orders never chatter. Whether the AI stays put under HOLD, takes the cover slot, and accepts being re-ordered every few seconds, is [verify]. Built, not yet run in the game (the squad index base is [verify]). Log `squad orders:`; snapshot `"mod"."squadOrders"`. `mevr context [word [secondsAgo]]` prints the block; log `squad context:`; snapshot `"mod"."squadContext"`.
- LE1 squad placement by an arc ([research/54](research/54-voice-squad-commands.md) "Placement by an arc", 2026-11-05; HostServices v32
  `setSquadPlace`; rules `core/vr/SquadPlace`, unit-tested; `game/SquadPlace`; host `plugin/SquadPlaceDraw`): **hold the right B on foot**:
  an arc leaves the right hand's aim like a thrown ball (`[SquadOrders] placeSpeedMS` 14, `placeRangeM` 30; traced segment by segment with
  `Actor.Trace`, level geometry only), a ring lies where it lands on floor; let go and they go there and hold it until called back (`squad_orders::GiveAt`'s hold until
  relieved, plus each one's AI `BioAiController.PushMoveToPoint`: **`QuickCommandMoveTo` ignores the point in VR**, it lands along the
  head's facing; `CallHold` sets the HOLD formation before the point, a drifted hold re-asserts the point, never a move; measured 0.6 m
  from the ring; the
  one dispatcher). **Who goes: the squad wheel at the right hand** (2026-11-05; B and the stick share the thumb): with two squadmates B
  first opens the power wheel's look at the right hand (`plugin/PowerWheel`'s second canvas, `squadwheel` layer; first squadmate left,
  Squad up, second right); the hand's travel lights a tile at 2.5 cm and picks it at 7 cm (one pulse for the first, two for the second,
  a long one for the squad), the wheel closes and the arc comes up; one squadmate: the arc at once. The ring names them (amber for one,
  blue for the squad). **B double-tapped: the whole squad back to Shepard.** Within `followWithinM` of Shepard: a follow
  (green); a wall, a steep slope or nothing in reach: called off (red). Off while `meleeButton = 1`, in the squad's or the power wheel,
  anywhere but on foot (`place = 0` off). The host draws it in a projection layer of its own (galaxy_draw's renderer, over the world).
  `mevr place aim <pitchDeg> [yawDeg] | release` without controllers. Logs `squad place:`; snapshot `"mod"."squadPlace"`, layers
  `squadplace-left`/`-right`.
- LE1 voice orders ([research/54](research/54-voice-squad-commands.md) "The voice path built", 2026-11-05; HostServices v31): **hold the
  LEFT grip at the left ear (the radio), speak, let go;** the open left hand hums in the radio zone, stronger nearer the ear
  (`[Voice] earCue`, `earCueStrength`; the holsters' contact buzz, `game/Voice` `EarCue`), so the spot is found by feel. The host owns the microphone and the recognizer: `ASI\voice\MEVR-Voice.dll`
  (`src/voice`, our C interface `VoiceApi.h` over Moonshine Voice's prebuilt MIT library and ONNX Runtime; `tools/fetch-voice.ps1` fetches
  them into `external/moonshine-voice` and the models into `models/voice`, both gitignored; `tools/deploy-asi.ps1` copies them to
  `ASI\voice`): WASAPI capture, a Moonshine stream per listen with `tailMs` after the release, partials every `intervalMs`, key-term
  biasing from the roster, word timestamps, the game's audio ducked; **the recognizer on one thread** (`[Voice] threads = 1`, Moonshine's `MOONSHINE_ORT_SINGLE_THREAD` set by the DLL before the models load; ONNX Runtime's default pool of every core, spinning, stalled the game 2 s per spoken order on 2026-11-06, gotchas/recognizer-on-every-core; the listen switch is applied on the DLL's worker, never under its lock on the render thread); `plugin/Voice` loads it on a worker (no DLL or models: voice off, one
  log line), listens on the mod's request or `[Voice] key`, reads `%LOCALAPPDATA%\MEVR\voice.request` (`wav <path>`, `listen <s>`,
  `keyterms`, `stop`). The mod (`game/Voice`, rules `core/vr/VoiceGesture`, unit-tested) claims the squeeze before the flat orders, joins a
  listen's lines and gives them to `squad_orders::Say`; a settled partial that parses whole is given early (`earlyDispatch`, `settleMs`);
  a refusal is two buzzes. **The squad's answer is the game's own line** (`game/SquadAck`: `BioPawn.OnChatterLinePlayed` on the squadmate's pawn is the
  answer, `SquadHandleChatterEvent` / `HandleChatterEvent` / `PlaySoundSet` heard too; traced 2026-11-05: a follow's bark is Shepard's own, a
  hold is answered by the squadmate through the HOLD formation, a `QuickCommandMoveTo` by nothing, so the order's sound set is played by us
  after `ackFallbackS` when no line came; `[SquadOrders] ack*`); power orders through `powerRoute = tactical | ai` [verify]. **The model tier**: `core/voice/Grammar` (per-scene GBNF, unit-tested), `core/voice/Llm`
  (llama.cpp's shared build loaded by name, the prefix cached, greedy under the grammar; compiled only with `external/llama-cpp`),
  `plugin/VoiceModel` (`[Voice] llm`, a GGUF in `ASI\voice\llm`), asked by the mod when the rules say "not sure"; data and fine-tune in
  `tools/voice-model` (`pipeline.py`: one config per run, resumable steps, sweeps, `runs.tsv`; research/54 "The fine-tune": the
  first LoRA on Qwen3-0.6B, 20,000 synthetic lines, 58 min on the 4090, 939 of 1,000 held-out lines exact; its q8_0 GGUF is
  `models/voice/llm/model.gguf`, which deploy-asi ships; under llama.cpp 285 of 300 exact at 0.62 s median on 4 quiet threads,
  **only with the chat template around the prompt** (`Llm`'s `Settings::chatTemplate`, the trainer's `SYSTEM` line; `[Voice]
  llmChat`) and `-` allowed as the grammar's order: without them 2% and 81%). Benches: `mevr-voice-bench` + `tools/voice-bench.py` over `tools/voice-tts-corpus.ps1`'s WAVs,
  `mevr-llm-bench`. **The menu's Voice page** (research/54 "The menu's Voice page", 2026-11-06): the microphone by name
  (the DLL's `MevrVoiceDevices`, interface v2: host and `ASI\voice` deploy together), a live input level bar, the recognizer's
  status, size, the radio hum and the hold-to-talk key; a new microphone, size or the switch restarts the recognizer on
  `plugin/Voice`'s worker. Logs `voice:`, `voice model:`, `squad orders: ... answered`; snapshots `"voice"` (host), `"mod"."voice"`,
  `"mod"."squadAck"`. Run in the game on the fake headset with a file feed (research/54 "In the game"); a real microphone and the
  fine-tuned model's answers in play are the checklist's (section 1).
- LE1 Thespian mode ([docs/thespian-mode-plan.md](docs/thespian-mode-plan.md), [research/70](research/70-thespian-mode.md):
  the log and the step-by-step guide; built 2026-11-13, **off by default**, `[Thespian] on`, the menu's Voice page >
  Thespian mode (experimental); HostServices v39 `setThespian`, the voice DLL's interface v3: host, mod and `ASI\voice`
  deploy together): in a conversation the player reads a reply aloud and it is taken; Shepard's recording is skipped.
  **The mod** (`game/Thespian`): while a wheel is up it reads the live replies as cards (every reply function of
  `BioConversation` takes a POSITION in `m_lstCurrentReplyIndices`; investigate topics are in that list, category 5; GUI
  style 4 is an unavailable reply; a later reply of a category an earlier one has can't be picked), asks the host's
  recognizer for an **open listen** (`setVoiceListen(2)`: no button, the game's audio not ducked; `game/Voice` stands
  down, `thespian::OwnsMicrophone` / `OwnsListen`), gives it the wheel's rare words as key terms, matches every update of
  the transcript against the cards (`core/voice/ScriptMatch`: in-order alignment with each card's line and label, decided
  while speaking or at the end; unit-tested) and lets **the turn's rules** (`core/vr/Thespian`, unit-tested,
  `tests/ThespianTests.cpp`) say when: a line read to its end after `endMs` (200) of quiet (`vr::voice::State::silentMs`,
  the DLL's clock over a noise floor), one stopped part-way after `pauseMs` (900) if the matcher is sure at the end and
  the strictness allows it (`strictness = relaxed | performer | method`: decided; half the line or the label; nine
  tenths), never on a guess, never while the other person still speaks (`m_fRemainingVOLength`: the wheel comes up about
  2.5 s before their line ends), talk nobody can place dropped after `staleMs`. **Never on a misheard word** (research/70
  section 10, after the owner's first session): cards with the same reply are one choice (`Card::reply`; the panel shows
  them as one row, the labels joined); words match Exact, Close or Loose (`Quality`: "Cairns" for "Saren's") and a lead
  that rests on a word only heard alike is not decided (`Result::doubtful`: `Mic::Doubt` "Not sure which: read it again or
  say its label", the words dropped for a second reading; log `thespian: not sure which:`); the key terms take a name at a
  sentence's start too (`core/voice/GameNames.inc`, generated: `tools/thespian-census.py --names`) and a name of several
  words as one term ("Eden Prime"). **A reply is taken as the wheel takes
  it**: `BioConversation.QueueReply(position)` (no wheel location, no sub-menu), only while `m_bDisplayingWheel`; then the
  player's actor is named to `engine/VoicePlace` with gain 0 (`Publisher::Thespian`) and `SkipNode()` is called once
  `m_pSpeaker` is the player and `m_nSelectedReply` names the reply (a tick earlier the skip is refused), unless the
  reply is `bUnskippable`; measured: the next line 125-140 ms after the commit. A pick by hand ends the turn and plays
  Shepard's voice (`handPick = silent`: silenced and skipped too). Stand-downs: no recognizer, a wheel whose text isn't
  English, a menu wheel (every reply a label only, `th::MenuWheel`: the rapid transit's `sta00_cab`). **The host** (`plugin/Thespian`, `assets/menu/thespian.rml` / `.rcss`; the layout is the owner's concept art):
  the panel the mod sends each tick (`vr::thespian::Panel`: rows, lit words, the microphone's mark, the other person's
  line and head) as one quad 0.90 m wide, 1 m from the eyes, under the line of sight to the speaker (ahead of the head
  on the 3D screen), placed once per wheel, its rows `vr::thespian::RowsRml`'s markup. **The game's own wheel is hidden
  while the panel stands** (the movie's Flash `HideWheel` through `oPanel.InvokeMethod`, `m_bDisplayingWheel` untouched, so
  the handler still takes the stick and hides it after a pick); **the left stick brings it back** (the handler's own
  `UpdateConversationOptions`) and the panel folds away; a turn ending with nothing taken shows it again (`[Thespian]
  hideWheel = 0` keeps it; `mevr thespian wheel show|hide`). Console `mevr thespian [cards | watch on|off | say <words> | pick <position> | on | off | auto |
  status | feed <wav> | stick <position>]` (`feed`: a WAV heard in the microphone's place by the open listen, the test
  without a voice; `stick`: the card taken as the stick takes it; the plot after spoken replies equalled the stick's in two
  conversations, saves compared);
  logs `thespian:`, `thespian panel:`; offline look `mevr-menu-preview`'s `thespian-*.png`. Offline tools (phase 0):
  `tools/conversation-scan --wheels` / `--vo-extract`, `tools/thespian-census.py` (3,072 wheels, 4,493 distinct lines,
  none said without a wheel), `mevr-thespian-bench` (text: 11,771 of 11,774 right, 0 wrong), `tools/thespian-vo-bench.py`
  (the recognizer over 1,200 of Shepard's recordings: 99.3% right, 0 wrong); their outputs are game text and audio:
  `scratch/thespian/` only. Not planned: "said in your own words" (the owner, 2026-11-14: ROADMAP.md "Not planned"). Not built: a hover look from gaze. [verify] in the
  headset: a real microphone's quiet clock in a noisy room, the panel's place and legibility (notes/headset-checklist.md).
- LE1 power wheel at the left hand ([research/55](research/55-hand-cast-powers.md), HostServices v28 `setPowerWheel`, v29 `setPowerLock`; `core/vr/PowerWheel`,
  `game/PowerWheel`, host `plugin/PowerWheel` + `PowerWheelDraw` + `PowerIcons` + `Glow`; `[PowerWheel]` in `ASI\LE1MEVR.ini`, appended by
  the module itself): on foot in VR, X held opens it at the left palm, fixed in the room, facing the eyes, with the player's mappable
  powers (the behaviour's `m_powers` through the shared table `FindPower`: the 2DA label, the shown name, discipline, icon); the left
  hand's travel toward a tile or the left stick picks; letting go of X equips (X tapped: a left trigger pinch, a left grip squeeze or X
  again). Equip = `BioPlayerInput.MappedPower` (journalled), which the push casts (the right stick click's tap no longer does, 2026-11-05).
  **The lock and the push** (research/55 section 7, `[PowerWheel] lock*`/`push*`): wheel closed, the left arm raised (`lockReachM` ahead of
  the eyes), the hostile nearest the left aim ray (`IsHostile`, not dead or dormant, `FastTrace` from the hand; 9 degrees to take, 16 to
  keep, 35 m, 0.35 s of blocked sight; nothing pointed at: the automatic resolver, the best within 30 degrees of the hand or 20 of the
  gaze, `autoLock`) is locked (`UpdateLock`) and marked by the host's `powerlock` quad (brackets facing the eyes); an open
  left hand pushed along its ray (1.6 m/s over 0.10 m, `StepPush`) casts the mapped power with `BioPlayerInput.ActivatePower(nmPower,
  oTarget, vTargetLocation)` at it (a place power with none: where `Actor.Trace` along the ray lands; no aim: at once); measured
  2026-11-05: the running `BioActivePower` keeps that target and point through the release, and Throw ragdolled the locked
  hostile 1.6 s after the push; dormant = `BioActorBehavior.bActive` false or hidden. Console `mevr powerwheel
  push|aimhead on|lock`; powers on a save without them: `GiveBonusTalent 49` then `ScaleTalentByIncrement 49 1` (Throw; 57
  Singularity: the cheat takes the 2DA's BonusID, research/55 section 7). **The player's powers fly nothing** (they land at the
  release, about 0.58 s after the cast; only other casters' fly, research/55 section 8), so **a bolt from the hand** (a prototype,
  section 9; `mevr powerwheel bolt [on|off|speed n]`, `vfx [all]` maps every power's effects) spawns the enemy version's projectile
  effect (Throw's: a biotic hand) at the left hand with `BioVisualEffect.CreateVFXOnPosition` and flies it to the target in the
  release delay learned from `BioPawn.ReleasePower`; where no enemy version is loaded, the power's own charge or omni-tool effect.
  **A cast with the weapon away** spent the cooldown for nothing (the release is the gun-out casting animation's notify): the mod
  sends `BioPawn.ReleasePower` itself at the learned delay (`mevr powerwheel unarmed on|off`), so casts work with the gun out
  (left hand alone) and with it holstered. **Self-cast powers by gesture** (section 10; `[PowerWheel] selfGestures`): the open
  left palm on the chest (Barrier, Shield Boost, Immunity, Adrenaline Burst), slapped onto the gun (Marksman, Overkill, Carnage,
  Assassination) or raised above the head (Unity), never the left trigger or grip; the gun's zone is a capsule from its drawn
  grip to muzzle, 4 cm above the bore, radius 8.5 cm (open hand, 0.6 m/s slap or 0.35 s dwell, once per stay). All three have
  orange-to-cyan targets and a dwell ring; a cast flashes cyan and names the power for 1 s, a refusal flashes red and says why,
  both with distinct two-beat haptics in both hands (existing lock/hint canvases, no new swapchain; section 10, 2026-11-07).
  **Only a ready power shows its target** (2026-11-09, the owner: Overkill's showed on every gun): available, not cooling down,
  and a gun power on its own gun (`vr::power_wheel::RequiredWeapon`: Marksman pistol, Overkill assault rifle, Carnage shotgun,
  Assassination sniper; with the game's `IsRequiredWeaponEquipped`); not ready, no target, tick or ring, and only a slap or a full
  dwell is answered ("Assault rifle only", "Cooling down N%"); log `power wheel: <power>'s gesture target ready|hidden: ...`.
  Never while the left hand holds the gun (the support grip, `SelfCastInput::holding`), nor after letting go in the capsule until
  the hand leaves it (`LookAfterStep`).
  **No power**, the wheel's last tile, writes the engine's None into `MappedPower` (back to neutral: nothing aimed or gestured);
  `kMaxEntries` 12, the View grew (host and mod together).
  One `power wheel: gesture attempt:` line records the closest approach, entry speed, hand/weapon state and outcome
  (`vr::power_wheel::StepSelfCast`;
  `mevr powerwheel selfcast`); powers that use the omni-tool (tech, or the omni-tool in their own effects) wear the gauntlet
  while aimed, gestured and 2.5 s after the cast. While on, X never throws a grenade on foot (the pad's `handPowerWheel` reservation,
  plus `grenadeButton` off; Throwables may only restrict it further); both taps and holds are reserved before opening.
  Menus, conversations, the Mako and other game modes keep their game X. While open the left stick, L3, X, the
  left trigger and grip are its own (`gamepad::kFlagPowerWheel`, `Latches::powerHeld` until released) and the squad's trigger stands down
  (`power_wheel::OwnsLeftHand`). **The look is the omni-tool's projection** (research/55 section 5 "The omni-tool's projection", 03a6a08;
  the squad wheel shares it): orange light over see-through tiles, the chosen tile ME1 cyan, no rings, spokes or N7 mark; **the light
  comes from the omni-tool's display on Shepard's hand** (2026-11-06, the user: "actually connect to the omni-tool"; research/55 "The
  light from the omni-tool, alive"): the mod sends `omni_tool::DisplayWorld` in the left grip's frame (`View::source`, the View
  grew: host and mod together), the host puts it on this frame's grip and where the eyes see it on the wheel (`SeenInPlane`), the
  grip itself without a display, the gap without a hand; it moves (shimmering cones, pulses out to each tile, faster to the chosen
  one, a breathing core in turning rings, a flare at a new pick; log `power wheel: its light comes from`). **How to cast it is
  shown** (2026-11-06, the user: "instructions to show the gestures"; research/55 "How to cast it, on a card"): after an equip a card
  where the wheel was names the power, draws its gesture looping and says how to cast it (`vr::power_wheel::Coach`, unit-tested;
  `[PowerWheel] coach` 3 equips per power per session; gone at the cast or after 8 s; on the hint's canvas), and the menu's
  controller guide has a Powers group (`guide_pick`, `guide_cast`, `guide_self`; X is "Power wheel"). The game's own Biomass from the game-art cache (Rajdhani without it), icons through
  `power_icons::Hologram`; a two-level bloom (`plugin/Glow`, its own device
  context state) adds light in the premultiplied quad. Offline look: `mevr-power-wheel-preview`. Tests: `tests/PowerWheelTests.cpp`
  (`RunPowerWheelTests`). Console: `mevr powerwheel [open|hand x y|pick n|equip|close|roster]` (no tracked controllers needed). **Biotics
  by gesture** (research/88, every game, on by default: `[PowerWheel] biotics`): one Biotics tile replaces the biotic powers the
  gestures cast; equipped, with the left trigger held and the hand off the gun (the focus; on the foregrip the trigger stays the
  weapon wheel's), the lift (low, palm up, raised), push, pull (arm out, yanked in) and slam (high, palm down, brought down) cast
  them, the same with a fist too the fist layer (`bioticFist*`: Warp, Stasis, Charge, Reave, Nova, Shockwave by game), and the
  grip alone, the hand still on the chest for 0.15 s, the trigger off then and 0.4 s before, the shield (the owner, 2026-11-25:
  a push from the chest came out as Barrier; its tick and target only then, its own cooldown; research/88 section 12; a lift
  or slam only when the hand rose or fell at least as far as it moved across, `bioticLiftUpright` 1: a rising punch is a punch;
  `core/vr/BioticGestures`, `TickBiotics`, `Coach::Biotics` card);
  `bioticLift`/`Push`/`Pull`/`Shield`/`Slam = auto | none | <label>` (ME1 Lift, Throw, Singularity, Barrier; the sequels
  Singularity, Throw, Pull, Barrier, Slam); `mevr powerwheel biotics`, `biotic <gesture>`. **The hand glows with the focus, the
  wrist's ring is the timer** (the owner, 2026-11-23; research/88 section 8): an ember while the powers cool, full when ready, a
  flare and a left-hand tick when ready again (`biotics::StepLook`), a ring of light round the wrist (one for ME2's and ME3's shared
  cooldown, a segment per gesture on ME1), drawn by our renderer on the drawn hand's bones (`vfx::EvaluateHand`, HostServices v46
  `setVfxHand`, `game/PowerVfx` publishes; ME2 now, ME1 and ME3 with their `EyeEffects` seam). **Let go like a ball, and a feel
  per gesture** (the owner, 2026-11-26; research/88 section 13): a motion still casts when the trigger (or a fist with it) was
  held as it began (0.1 s at least) and let go at most `bioticFocusGraceS` 0.25 s before it is recognized (a push is recognized
  0-40 ms past its half-way point); the detectors report a wind-up (`Step::building`, `progress`; the push's `pw::Push::progress`)
  and `core/vr/BioticHaptics` plays each gesture its own hum as it builds (only when its power would cast), snap as it casts and
  thump as the game's power leaves the hand (ME1's ReleasePower, the sequels' projectile within 4 m:
  `power_vfx::PlayerProjectileSpawns`), with a click for the focus and a heavier one for the fist (`bioticHaptics`; HostServices
  `hapticPulseHz`/`hapticContinuous`, no host change); logs `... counted though the trigger was let go`, `... wound up to N% ...
  not cast`. Logs `power wheel:`; snapshot `"mod"."powerWheel"`, layers `powerwheel`, `powerhint`, `powerlock`.
- **The power VFX** (T59, [research/86](research/86-powers-and-vfx.md) sections 7-9; the owner, 2026-11-23: our own renderer for
  what the player casts, host-led, a modern blend true to Mass Effect, the owner's Jupiter's Stone work as MIT): the first kit is
  Biotic Charge's dash, `core/vr/VfxDash` (stateless: a frame is a function of the time and the dash; unit-tested),
  `plugin/VfxDraw` (D3D11: an RGBA16F effect buffer, an RG16F distortion buffer, a five-level bloom, the effect's light on the room
  from the eye's depth, a composite that never passes white), offline `mevr-vfx-preview <folder> [--distort uv] [--bloom k]`. In every
  game's eyes through `plugin/Vfx` at the seam `MevrSeams::EyeEffects` (ME2's and ME3's after each head-tracked stereo eye's copy;
  ME1's at its submit, its Stereo 2 pair kept acquired while `EyeEffectsWanted`, since its pose tag is chosen after the copies:
  research/86 section 9.12; never the 3D or a head-locked screen; with the pose and FOV the eye is submitted with; its own device
  context state; shaders compiled on a worker), fed by `game/PowerVfx` (HostServices v45 `setVfx`, the charge
  script seen through `BioPowerScript.StartPhase`, its clock the caster's: the world's `TimeSeconds` times its `CustomTimeDilation`;
  `[Vfx] dash = 0` by default until the headset check, `mevr vfx feed on|off` live). `mevr vfx dash <m> [at <game s> [holdS]]
  [stay]` tests it without the power (the pawn moved to B at TeleportDelay unless held or `stay`); `[Vfx] on`, `bloom`, `distortUv`,
  `roomLight`. The eyes' depth comes from the depth layer's capture, which runs capture-only for the VFX where the layer is off (the
  taps copy only while a dash is fresh; hooked at attach only with `[Vfx] dash = 1` or `[Stereo] submitDepth = 1`; not on ME1). The landing is a partial burst at the game's ImpactDelay on the
  target's near side; a body of light in a charge pose lunges ahead of the player with echoes along the path (`Settings::
  projection`; research/86 9.9). **The player dashes** (the owner's choice, 2026-11-23, one behaviour, no setting; research/86
  9.11): the view sweeps from A to B over the last 0.18 s before the game's teleport (`vfx::move`: the host's hold through the
  seam `MevrSeams::ViewMoveOffset` in ME2's view hook; before the teleport, so the game's camera at A sees all it passes), inside a
  partial biotic tunnel centred on the head, the world streaking toward the target, with a hum, a kick and a thump in the hands;
  `DashEvent::running` keeps a pause from running the clock on. Log `vfx: move:`. The host evaluates the kit: a change to it needs the host redeployed. `tools/le2-halcyon-run/
  vfx-dash.ps1` (`-Only strip`: the game's own Charge and the game's plus ours at the same frozen moments, `mevr vfx freeze <s>
  ...`). **A Soldier gets the Charge** with `mevr vfx givecharge` (research/86 9.10): the shipped build has no cheat manager and
  ME2 loads only what `BIOEngine.ini`'s `[SFXGame.SFXEngine] DynamicLoadMapping` lists, so it loads the class
  `SFXGamePawns.SFXCharacterClass_Vanguard` through `SFXEngine.LoadSeekFreeObject` (its package holds the class's powers), takes
  `SFXPower_BioticCharge` in the same call (the next collection frees an unheld seek-free object) and gives it with the game's own
  `SFXPowerManager.AddPower`. The feed hooks the charge's own `SFXPowerScript_BioticCharge.StartPhase` (an event: ProcessEvent,
  and the override is what runs). ME2's Charge targets the game's own selection, so the hand wheel's push puts the lock's target
  there for its `ActivatePower` call; drones refuse it (`mevr vfx chargedrones on` for tests on Save 4). Logs `vfx:`, `power
  vfx:`; snapshots `"vfx"`, `"mod"."powerVfx"`. **The bolt** (research/86 sections 10.6-10.7; `core/vr/VfxBolt`, HostServices v48
  `setVfxBolt`, `game/PowerVfxBolt.inc`; `[Vfx] bolt = 1` by default since 2026-11-24 (the owner), `mevr vfx bolt feed off` live; so
  the sequels' depth taps hook at attach for every player, and the renderer warms up once before the first cast): every
  accepted cast of the kinds `[Vfx] boltPowers` lists (`throw` by default since 2026-11-25, the owner: only the throw kind;
  `throw, pull, warp` as before: Throw, Pull, Warp; Lift, Lash as Pull; Flare, Singularity as Warp: `bolt::KindOfPower`) charges in the drawn
  left palm and flies to the target in its kind's colours (each sprite and ribbon names its palette, `Frame::palettes`: one pass
  for every effect). ME1's arrives at the game's release (`NoteBoltRelease`); the sequels' ride their own projectile, handed over
  by ME2's `BioActivePower.SpawnProjectile` event (moved there to the palm with `SetLocation`) and ME3's
  `SFXPowerCustomAction.ReleaseProjectilePower` (both pooled: a run takes only one spawned within 4 m of the player while it
  waits), the hit their `Explode`. `mevr vfx bolt <throw|pull|warp> [m] [at <s> [holdS]]` tests it without a power.
  **Round cover, automatic** (research/86 section 10.10, the owner 2026-11-24; `core/vr/PowerArc`, `game/PowerArc`): each aimed
  cast's way from the palm to the chest is the straight line if clear, else the gentlest clear curve left, right, over or hooking
  in late (`Engine.Actor.Trace` with actors, a 12-unit box, the target not counted; at most 220 traces); the bolt draws it
  (`bolt::Event::bend`, `curved`) and on the sequels the game's projectile flies it (its own seeking off: ME2 `AcquiredTarget`,
  ME3 `bSeekingEnabled`; its `Velocity` set each tick by `power_arc::Steer`). A lock survives cover 3 s (`lockCoverS`), and a push
  with nothing locked seeks within `seekDeg` 25 (seen or behind cover, if a way reaches it). `[PowerWheel] arc`, `arcOver`,
  `arcMaxBendM`; `mevr powerwheel arc [on|off|auto | find [maxM] | force <left|right|over> <bend> | force off]` (find: a point
  behind cover near the player; force: every way that curve, to check the steering without cover); `tools/power-vfx-audit.ps1
  -DroneAt "x y z"`; log `power arc:` (each cast's target's physics, health and shields 1.2 game seconds later, and on the sequels
  what the Explode's own call did; `mevr powerwheel arc`'s `lastSeek`, `lastFlight`, `lastWatch`). **Enemy first, shown before the
  push** (research/86 section 10.11, the owner's yes 2026-11-24: one rule the player can rely on, every game): every aimed power,
  target or place, takes the locked enemy, else the sought one (nearest the hand's ray within `seekDeg`, in sight or behind cover,
  a way reaching it), else a place power's spot on the level, else is refused (core `PickAim`, `SeekOrder`: the one shown kept while
  nothing beats it by 4 degrees); the marker stands on that answer before the push (`game/PowerWheel` `UpdateSought` every 0.2 s,
  `TakeSought` at the cast: what it marks is what the push takes), an enemy behind cover with broken brackets, a hollow centre and
  an arch (`LockView::hidden`, a padding byte: same size). The biotic gestures all seek by the gaze too. **The gun's target
  first** (research/86 section 10.12, the owner's yes 2026-11-25: "firing at a nearby enemy but the biotic aim is still at the
  far away one"): pointed at by the left hand, else the hostile within `[PowerWheel] lockGunDeg` 5 of the held gun's barrel
  (`weapon::Current`; `LockCandidate::gunDeg`, `LockState::gun`, kept 3 degrees wider or 1 s after the gun leaves it), else the
  automatic resolver and the seek, which weigh nearness 1 and 0.6 degree a metre (`kAutoNearDegPerM`, `kSeekNearDegPerM`; were
  0.1 and 0.05). `mevr powerwheel lock`
  (`the marker shows ...`), status `lock.pick`/`sought`/`soughtHidden`; `mevr powerwheel push marked [s]` (tests: a push once the
  marker shows a hostile behind cover). **The hidden-enemy fixture:
  `tools/power-arc-cover.ps1 -Game LE1|LE2|LE3 -Holder <you>`** (inside an open stretch with the class's powers; research/86
  10.10.1): a spot from `arc find` (`-Places`, `-CoverPlaces N` beside CoverLinks, `-DensityPlaces N` beside dense mesh cells), an
  enemy there (ME2: the level's drones moved, its factories fired, `-Spawn`; ME3: `mevr spawnarch <n> x y z [yaw] [noai]`, a pawn
  archetype spawned, its controller and the level's combat squad's `AddMember`, pushed in the same tick, `-Template`; ME1:
  `spawnpawn` then `mevr setloc <n> x y z`), the lock's scan checked ("behind cover from the ray", nothing locked), a push per
  power; `cover.md`/`cover.json` say hidden, curved, the game's projectile on it, took effect. Seen on the fake headset on all three
  games: Throw, Pull/Lift and Warp sought an enemy wholly hidden from the hand, curved round or over its cover and took effect
  (ME2 drones: Throw killed one inside its Explode, Warp shields 180 to 16; ME3 troopers: thrown, health 251 to 85, 190, 60; ME1
  mercenaries: thrown, lifted, Warp health 45 to 39); enemy first since: on all three the marker showed the hidden enemy before the push and the push took it, research/86 10.11).
- Players' installer ([research/33](research/33-installer.md)): `MEVR-Setup.exe` (`tools/setup`, the in-game menu's
  RmlUi glass style; pages Welcome, Install, Optional content, Settings, Repair, Uninstall, Launch) over `src/install`
  (unit-tested): finds the game (Steam, EA app, a picked folder), checks the exe version and the OpenXR runtime,
  installs the monolithic ASI, fonts, menu, Halcyon's release `MELEVR.ini` only if missing (then deploy-asi's per-slot
  fixes), the VR game settings, and records it all in `ASI\MEVR-install.json` with backups and key-level ini edits (one
  per line of a repeated key), so Uninstall restores the game exactly. QA fixes (research/33 section 7): Halcyon's
  upstream MELE-VR (`dxgi.dll` marked "MELEVR", `openxr_loader.dll`) is renamed to `*.mevr-off` and put back on
  uninstall; a `bink2w64.dll` another tool put over ours is never touched; the mod's run-time files (`LE1MEVR.ini`, its
  logs) are recorded as user data, so a full uninstall deletes them (and `%LOCALAPPDATA%\MEVR` only when its box is
  ticked); "installed" means the manifest has the mod; a read-only `GamerSettings.ini` is a warning, not a failure. The ASI loader is our own `bink2w64.dll` (`src/loader`, `MEVR-Loader`: 80
  forwarded Bink exports, ME1's 79 and the launcher's `BinkOpenMiles`, the SPI interface, the DRM wait by sampling `.text`;
  ctest `mevr-loader`), unless LEBinkProxy is there; **it goes into `Game\Launcher` too** (research/33 section 12), where
  with `-game 1` it starts Mass Effect 1 with the launcher's arguments and with `-autoterminate` ends the launcher.
  **One click** (the user, 2026-11-05): the Welcome page's Install installs at once with the defaults (Options opens the
  Install page), then the same button is Launch. Launch starts SteamVR first when it is the active runtime (waits up to 60
  s; other runtimes get a line saying what to start), then, on Steam, asks Steam for `-applaunch 1328670 -game 1
  -autoterminate` (`MassEffect1.exe` started directly hands its start back to Steam, which then waits on its "launch with
  these arguments?" dialog: research/33 section 11); the EA app build still starts `MassEffect1.exe` directly [verify].
  `MEVR-Setup.exe --launch` does the same from the command line. Tested on the real game (sections 11, 13): install, verify
  then Repair, uninstall byte for byte, Launch through Steam to gameplay in one click. The game copies its live settings into
  `BIOEngine.ini`'s `[SystemSettings]` during play, so Setup records the VR keys there too (`settings::ApplyEngineSettings`);
  what the mod writes there later (Halcyon's profile resolution, the first VR start's eye size, `DepthOfField`) Uninstall
  puts back too (`settings::ModWrites` from `MELEVR.ini`, `ini::Record`). A game never started (no
  GamerSettings.ini) keeps the chosen settings as `pendingSettings` in the manifest and offers "Start the game once";
  the resolution's default without a known headset size is **Automatic** (`auto`, 2026-11-04, the owner): Performance now,
  the manifest's `eyeSizeAtFirstStart`, and the host's `main_menu::FirstStartEyeSize` sets 0.85 of the headset's eye size
  (FSR, on by default, scales it up; Setup's "Headset" choice is the same 0.85) at the first VR start for the launches after
  it, once (`[Display] eyeSizeSet = 1`; log `first VR start:`);
  Repair applies them once the file exists, puts back what Steam's "verify files" removed (loader, TOC entry) and the
  status lists what it would fix (research/33 section 9). Texture packs: the pack's page
  plus Mass Effect Modder's CLI, never bundled or auto-downloaded (Nexus terms). In game, Display > Optional content
  writes `%LOCALAPPDATA%\MEVR\setup.request`; the host's ExitProcess hook starts `ASI\MEVR-Setup.exe --request`.
  Test only on a fake game: `tools/setup/test-fake-game.ps1` (`scratch\fakegame`); pages offline:
  `MEVR-Setup.exe --preview <folder>`. Release: `tools/package-release.ps1 [-Zip]` into `dist\` (local only; it copies
  the third-party licence texts into `licenses\` and refuses while the ASI links LExSDKv2 unless `-LexSdkPermission`).
  **LExSDKv2 has no licence, so the players' build has none of it, on any game** (LE1 2026-10-26; LE2 and LE3
  2026-11-16, T04, research/34 section 6.4): the release (monolithic) build sets `MEVR_LE1_LESDK=OFF`, `MEVR_LE2_LESDK=OFF`
  and `MEVR_LE3_LESDK=OFF` (CMake; each defaults to `MEVR_HOT_RELOAD`), no game links `LESDK-<game>` and
  `engine/ReflectCheck`'s cross-check compiles out (`MEVR_NO_LESDK`: it logs `reflect: no LExSDKv2 cross-check in this
  build`). Development builds keep it; `package-release.ps1` refuses a build tree whose LE1, LE2 or LE3 ASI links it.
  Never add LExSDKv2 use to a code path a players' build compiles.
- **One installer for the three games** ([research/33](research/33-installer.md) section 17, T52, 2026-11-16): the game is
  a parameter (`install/Game.hpp` `GameSpec`; `Layout{root, game}`, `Layout::Paths()`; `MEVR-Setup --for LE2|LE3`, or the
  game whose folder `--game` names); each game has its own `ASI\MEVR-install.json`; the launcher's loader is shared and
  stays until the last game is uninstalled; a sequel's `MELE2VR.ini` next to the exe is never written if one is there.
  **The sequels are not offered** unless `MEVR-Setup.ini` has `[Setup] games = LE1, LE2` and the payload their ASI
  (`tools/package-release.ps1 -Games`, which refuses a sequel linking LExSDKv2). Tested on fake games only
  (`tools/setup/test-fake-game.ps1 -Games LE1,LE2,LE3`; `-Setup <old exe> -Trace <folder>` proves ME1 unchanged between
  two builds). Never add an LE1 path constant (`install::paths`) to a step that should work for every game.
  **Offered since 0.4.0** (the owner, 2026-11-20: ME2 and ME3 as an alpha; `package-release.ps1 -Games LE1,LE2,LE3`), and our
  launcher loader boots `-game 2` and `3` too (T51). **The moving bodies** (research/33 section 18, `install/Bodies`): Install
  runs `payload\rig\mevr-rig.exe bodies` (tools/rig, self-contained, Legendary Explorer's library) on the player's own game
  files, last and at below-normal priority, puts the packages in CookedPCConsole with TOC entries in the manifest and the
  index and colliders in `%LOCALAPPDATA%\MEVR\rig\<G>`; a failed build only warns. Never ship the built packages.
- Report a problem ([research/33](research/33-installer.md) section 8): MEVR Setup's page (or `--report [--snapshot]
  [--perf]`), the menu's Advanced > Diagnostics > Report (`plugin/ReportRequest`: starts `ASI\MEVR-Setup.exe --report
  --from-game` at once, background priority, no window) and the crash offer (`install/ReportMarks`) write a redacted
  `MEVR-report-<date-time>.zip` to the Desktop with REPORT.md first (`install/Report`, `install/Zip`; unit-tested). Never
  uploads anything. Issue form: `.github/ISSUE_TEMPLATE/bug.yml`. The build's commit: `tools/cmake/BuildInfo.cmake`.
- **The owner's dev settings are the shipped defaults** (2026-11-05, after the first QA pass of the release found the
  release without them): `[Hands] handPitch = 90` (`vr::menu_settings::kHandPitchDefault`: the game's hand model sits 90
  degrees off the grip pose; the menu's hand-angle row trims around it), `[Performance] sharePass = 5`,
  `umbraSecondEyeClearBits = 2`, `[Performance] earlyFrameWait = auto` (the late wait for a streamed Meta headset: a Quest stuck at half rate after every load with the early one, research/22 2026-11-07), `pacingRecovery = auto` (bounded recovery for streamed Meta headsets, off otherwise), `pacingRecoveryTries = 3` per level, `frameLoop = halcyon` (`full` overrides earlyFrameWait for the wait/begin-before-render experiment; research/22), `[Upscale] method = fsr`, `[Game] pauseUnfocused = 0`, the render target at 0.85 of the
  headset's eye size, and in Halcyon's fresh `MELEVR.ini` (`ini::HalcyonReleaseIni`, `tools/deploy-asi.ps1`) `decoupledPitch = 1`,
  `cameraOffsetEnabled = 1` (right 0.078, up -0.082) and `screenDistanceEnabled = 1` (0.674). A new setting the owner tunes in
  their own file is a candidate default: compare `ASI\LE1MEVR.ini` and the active `MELEVR.ini` profile with a fresh install's.
  Since 2026-11-07 the X/grenade defaults are `[Throwables] grenadeButton = 0` and `hands = both`: X selects powers,
  a grip at the left chest (either hand by default since 2026-11-07) takes a physical grenade.
- Release engineering (docs/release-checklist.md section 5): **the version is written once**, `project(MEVR VERSION x.y.z)`
  in `CMakeLists.txt` (generated `mevr/Version.hpp` for the C++ and the `.rc` files; the binaries' ProductVersion is
  `<version>+<commit>`; the menu's About shows both). `tools/package-release.ps1` refuses a dirty tree (`-AllowDirty`), a
  version or tag other than CMake's, binaries not built from HEAD, check-spdx or ctest failures (`-SkipTests`), and puts the
  PDBs in `dist\MEVR-<version>-symbols` (the binaries name theirs without a path: `/PDBALTPATH`). CI:
  `.github/workflows/build.yml` (windows-2022 for VS 2022; the players' build without LExSDKv2, ctest, check-spdx, check-okf)
  and `release.yml` (a `v*` tag: the package without the cockpit, as artifacts; nothing published; it signs the three
  binaries through SignPath Foundation once the repository has the SignPath variables and token, docs/code-signing.md,
  `.signpath/artifact-configuration.xml`). Every binary's ProductName is "MEVR" (SignPath's rule; Setup finds our loader
  by "MEVR" in it). Setup's icon:
  `assets/icon/mevr.ico` from `tools/make-icon.py`. Player-facing changes go in `CHANGELOG.md`.
- Trilogy check: `build-trilogy/` (configured with `-DMEVR_BUILD_LE2=ON -DMEVR_BUILD_LE3=ON`) must
  keep building all three games. Per-game field spellings go in `src/engine/GameAdapter.hpp`;
  per-game addresses sit next to their use (e.g. `engine/SceneView.cpp`).
- Offline tests: `cmake --build build --config Release --target mevr-tests`, then
  `ctest -C Release --test-dir build`. Put game-independent math there. A test's scratch files go under
  `mevr::tests::TempRoot()` (`tests/TestTemp.hpp`, `%TEMP%\mevr-tests-<pid>`), never a fixed name in `%TEMP%`: every
  worktree's tests share it.
- `tools/vr-game-settings.ps1` sets VR-friendly GamerSettings.ini values (VSync, motion blur,
  film grain off, HDR to SDR, 16x anisotropic filtering); `-Restore` puts the user's originals back. On
  LE1 it also does what Halcyon's installer (`MELE-VR.bat`) does: a borderless window (a bordered one is
  capped at the monitor's height, which broke stereo), dynamic shadows off, frame smoothing off, and the
  stereo target, mirrored into `MELEVR.ini`: Halcyon's ladder (`-Quality`, Performance 3072x3188) on the
  first apply or when asked, else `-ResX/-ResY`; a later apply keeps the target. Since 2026-10-23 it is
  the headset's own eye size (2824x2880 on the user's PS VR2: the GPU was over budget at p90 rendering 18%
  more pixels than displayed, research/22). The deploy installs Halcyon's *release* `MELEVR.ini` (its tuned
  code defaults), not the older `src/halcyon/le1/runtime/MELEVR.ini`, which pins stale values.
  **BIOEngine.ini's `[SystemSettings]` wins over GamerSettings'** for `DynamicShadows` and `MotionBlur` (measured
  2026-10-23, research/35), and the game rewrites that file (after every `scale set`; a launch put the defaults
  back once), so **the mod applies the VR values itself** (`game/SystemSettings`, hot-reloaded): `scale set
  DynamicShadows False` on every game (ME1's cost lever; on ME2 and ME3 since the owner's ME2 test of 2026-11-17 night: the
  shadows differed between the eyes, "disable the shadows entirely for both eyes"; there `LightEnvironmentShadows False`
  always too, `engine::adapter::kVrDynamicShadows`, `kVrCharacterShadowsOff`; Setup's sequel path still writes the game's),
  `MotionBlur False`, `FoliageDrawRadiusMultiplier 0.5` (and `LightEnvironmentShadows False` while
  the second eye is a replay, sharePass 2/3/5: the right eye drew character shadows where the left eye sees them, research/37
  2026-11-13; **the host says whether it is**, HostServices v43 `secondEyeIsReplay` = `render_levers::SecondEyeIsReplay()`,
  false on a game where sharePass stands down: there the mod puts the player's own `GamerSettings.ini` value back, since
  the game had written our earlier False into `BIOEngine.ini`, except that every game's character shadows are off always
  since 2026-11-18 (`kVrCharacterShadowsOff`; the owner: "shadows permanently disabled" on all three games); a host before v43:
  the file's `sharePass` rule on LE1 only, `engine::adapter::kOlderHostReplaysSecondEye`) through the local player's console
  once a player exists, **again after every level change, each boolean through its opposite first**, and the shadow keys alone
  again after every return to gameplay while the native blur guard skips the full reapply (2026-11-18: cinematics turned them
  back on; gotchas/system-settings-precedence) (research/35
  attempt 49, 2026-10-28: the save's level rendered with the blur although the ini and the title's `scale set` said
  off, and the same `False` there did nothing while True then False turned it off; in stereo the blur's velocity is
  the other eye's view, so every surface smeared its own way in runs of frames: the "assets shift in different
  directions" report); `[SystemSettings]` in `ASI\LE1MEVR.ini` overrides any key (`apply = 0` off); log `system
  settings:`. The tool writes the same three into BIOEngine.ini too. At a heavy spot shadows off and the foliage
  radius took the render thread from 9.35 to 6.88 ms and the GPU from 8.4 to 4.9 (the grass costs per instance,
  twice a frame in stereo; 0.25 pops the grass in too close); motion blur on smeared one eye and not the other
  every few seconds (the blur's "previous frame" is the other eye's view: one shared view state). The engine's
  `show <category>` console toggles attribute a frame's cost by category; `scale set <key> <value>` sets a
  SystemSettings key live (works for those, not for DetailMode or the LOD distance scales).
- The mod connects to Windows' active OpenXR runtime (Oculus, or SteamVR for Steam Link). The
  user currently uses Steam Link / SteamVR.
- The game's D3D11 device is SINGLETHREADED: no deferred contexts, and all D3D/XR work happens
  on the render thread inside the host's Present callback. Its backbuffer is FP16 (scRGB, linear).
- Quitting from the headset's menu (session EXITING) must turn VR off, not recreate the session.
  The host hooks ExitProcess so XR shuts down before the Oculus DLLs unload.
- Our targets build with `/W4 /WX /permissive`. The SDK's generated code emits warnings
  (C4315, C4789) that aren't ours.
- The LExSDKv2 submodule tracks the `RVA` branch (hardcoded RVAs for 2.0.0.48602). The plugin
  fails closed on any other exe version, and (since research/34 stage 4) unless every address in
  `engine/Addresses.hpp` is where the table says (`core/Exe`: .pdata bounds and byte patterns; the log names each one
  that moved). A new raw address goes in that table with a pattern (`tools/rva-patterns.py`); ctest `mevr-rva-table`
  fails if a `k...Rva` constant isn't in it.

## Test loop (LE1): see what the headset shows, replay a session

Use it to check VR changes yourself instead of asking the user what they see
(`src/plugin/TestLoop.hpp`; host side, so changes need a redeploy). Everything lives in
`%LOCALAPPDATA%\MEVR`; the log lines start with `test loop:`.
- **An unattended run in the game: `tools/fake-headset-session.ps1`** (skill `fake-headset-run`): deploys, backs up the saves and
  inis, fake headset on, launches through Steam, waits for a player, dot-sources your run script, and always puts everything
  back (saves the run made moved aside, never deleted); `%LOCALAPPDATA%\MEVR\sessions\<stamp>-<tag>`. Land a worktree's commit
  with `python tools/land-on-main.py <main> <commit>` (compare-and-swap; another session's edits in the main checkout merged
  three-way). Worktrees whose work is on main stay on disk with their builds (1-6 GB each; H: filled up on 2026-11-13):
  `python tools/clean-worktrees.py` lists the finished ones (clean, on main, idle 12 h), `--apply` removes them.
  Run folders and snapshots are pruned before every run (`tools/prune-run-data.py --apply`, called by `fake-headset-session.ps1`
  and `prep.ps1`: runs over 3 days old but the newest 20 and any open stretch's, snapshots over 7 days; never recordings or perf
  captures); C: fell to 15 GB free without it (gotchas/run-data-fills-the-disk).
  First-person scenes are judged from above with the skill `first-person-scene-audit`.
- **Is the world drawn? `tools/game-watch.ps1`** (2026-11-20, the owner: "you need a better system for polling the failure
  to load"; gotchas/console-answers-during-a-stuck-load): the console answers on a loading screen, so never judge a load by
  console answers. The host writes a `"world"` block into `testloop.status` every second (development builds: `unixMs`, the
  last Present, the last Present with a scene render; `render_levers::WorldDrawn`, all three games); `-UntilWorld [-TimeoutS
  120]` after any action that can start a load (a pick, a travel, a save's load) exits 0 once drawn, 2 with evidence in
  `%LOCALAPPDATA%\MEVR\game-watch\` when not, 4 if the game went away; `-Watch` prints a `STUCK` line once a state without a
  drawn world outlasts `-LimitS` (120 s; the coordinator runs it under its Monitor during lanes' runs); `tools/console.ps1` and
  `Steer-Ask` warn on every command after 30 s without one.
- **Repeatable cafeteria QA:** [tools/qa-cafeteria/README.md](tools/qa-cafeteria/README.md) documents the checked
  CIC-to-mess-table walk, High/Current workload, clean turn capture and backup/restore runner. Use `run.ps1 -Plan`
  first, coordinate exclusive native-session ownership, and supply the reviewed ASI hash. Sources generate their
  inputs; saves, captures and run receipts stay in ignored scratch folders.
- **Snapshots:** `tools/snapshot.ps1 [-Count N -Interval s -Delay s -Tag x]` writes
  `snapshot.request` and waits. Output in `snapshots\`: `<stamp>-left.png` / `-right.png` (what
  each eye shows: the world plus our HUD panel, reticle, the game's wheel and Halcyon's
  menu, sight, scope, composited like the runtime does), `-left-world.png` (world layer alone), `-hud.png`,
  `-wheel.png`, `-menu.png`, and `<stamp>.json` (head and eye poses/FOVs,
  controllers, aim ray, host view, the mod's arm IK / hand aim / weapon / support grip / holsters /
  squad state, every layer). The JSON
  is written last. Read the PNGs to look.
- **Recording:** `tools/record.ps1 -Seconds N` (or `-Start` / `-Stop`) writes `record.request`;
  frames go to `recordings\<stamp>.mevrrec` (head eye views, both controllers' poses and inputs, the floor sample).
  `python tools/mevrrec.py --latest [--csv out.csv]` summarizes or dumps one.
- **Replay:** `tools/replay.ps1 [-Path f] [-Loop] [-Inputs] [-Fovs] [-Wait]` / `-Stop` writes
  `replay.request` (`<path|latest|stop> [loop=1] [inputs=1] [fovs=1]`). The recorded head (the runtime's
  FOVs kept, or the recorded per-eye FOVs with `-Fovs`: a PS VR2 recording's asymmetric projections on the
  fake headset, research/37) and controller poses stand in for the live ones; buttons and sticks only with
  `-Inputs`. Since 2026-11-19 a replay drives the host's floor sample too (the recording's own, version 2, else the live
  one moved by the replayed head's height), so a recorded crouch, lean or reach reaches posture, floor lock, body scale and
  the holsters on the fake headset (`make-walk-recording.py --stand-eye`; gotchas/replay-leaves-the-floor-sample-live).
  Replay + snapshot = look at a recorded pose: `tools/replay.ps1 -Loop`,
  `tools/snapshot.ps1 -Delay 2`, `tools/replay.ps1 -Stop`.
- **Player triggers:** End = snapshot, Home = recording on/off (game focused); a quick tap of both
  stick clicks = snapshot (both down within 100 ms of each other and up within 300 ms of the first
  press; held 400 ms they open our main menu instead, never both: `gamepad::UpdateStickChord` in
  `HalcyonBridge`; L3 is held back 100 ms so the tap is never a crouch, and R3 opens the power wheel only
  after 300 ms alone); our menu's Advanced > Diagnostics (Snapshot, Record) and the classic menu's VR
  hands tab ("Test loop": snapshot in 3 s, record, replay the last recording). There's no controller
  chord for recording (the left grip is the gun's support grip, the right holds the gun).
- **Frame timing** ([research/22](research/22-performance-levers.md)): `tools/perf-probe.ps1 [-Seconds 20
  -Delay s -Tag x]` writes `perf.request` (or our menu's Diagnostics, or the VR hands tab: "Measure frame
  timing"); `plugin/PerfProbe`
  records each frame's steps on the render thread (time, busy time, draws, GPU timestamps mapped onto the
  CPU clock, access violations) and each game-thread tick into `perf\<stamp>-frames.csv`, `-ticks.csv` and
  `-probe.json`, then `python tools/perf-probe.py [--latest]` says whether the render thread, the GPU or
  the game thread sets the pace. Its "poses -> submit, wall" row is what fpsVR / SteamVR call the CPU frametime
  (xrWaitFrame's return to xrEndFrame, wall time: holds and idles count; research/35 attempt 41); `tools/fpsvr-session.py`
  reads fpsVR's own per-session records (`%LOCALAPPDATA%psVR`) of what the player's headset sessions showed. Seams: `MevrBridge::PerfPresentScope` / `PerfPass0Captured` /
  `g_perfDraws` and the wrapped `xrWaitFrame` / `xrBeginFrame` / `xrEndFrame`. `tools/perf-monitor.ps1`
  adds whole-GPU load; `tools/sample-render-thread.ps1` samples the render thread's stack from outside
  (`mevr-stack-sampler`): where its time goes by module and function, no redeploy.
  **Measuring without a person** (research/35 attempts 40-43): `tools/fake-headset.ps1 -On` (SteamVR's null driver; `-Off`
  gives the real headset back; it also registers the null driver's chaperone universe "2", else vrmonitor launches room setup
  after every SteamVR start and vrserver kills the game at the title 5 s later, silently: research/35 "Setup for measuring"; **it also
  pins the game's OpenXR runtime to SteamVR's manifest** through `[Debug] openxrRuntime` in the deployed `LE1MEVR.ini`, which the
  host's static loader takes as `XR_RUNTIME_JSON` (`plugin/HalcyonBridge`): the machine's active runtime is Virtual Desktop's or Meta's
  while the owner tests a Quest, and the null driver lives in SteamVR (xrGetSystem -35, 2026-11-09); `-Off` removes the key), `tools/launch-game.ps1` (EA's Link2EA from a scheduled task, PLAY and the title's Enter by
  keyboard from a foreground shell; never start the game from this shell: the harness's job object breaks the EA app;
  **`-Steam`** asks the running Steam instead, which works while the EA app sits in a job: research/50),
  `tools/console.ps1 "mevr density 2000"` (the densest mesh cells), `"mevr crowd 1000"` (where the characters stand),
  `"mevr stream list"` / `"mevr stream touch <BioTriggerStream_N>"` (a hub's streaming volumes: touching one streams its area
  in as the player's walk would; the Citadel's Wards, Presidium, C-Sec: research/50), `"god" "ghost"` then `"set SFXPawn_Player Location
  (X=..,Y=..,Z=..)"` to move Shepard (Actor.SetLocation through ProcessEvent did nothing until 2026-11-03: the gotcha below), `tools/spot-survey.ps1`
  (each thread's work, the GPU's, draws and characters near per spot under a replayed head recording; a spot's fourth word
  is a volume to touch first; `tools/make-look-recording.py` writes a head turning a full circle, so every direction counts), `tools/measure-levers.ps1 -Key k -Values 0,1 [-Inputs]`
  (an A/B under the replay; `-Inputs` walks and shoots as recorded), `tools/fpsvr-session.py` (what fpsVR recorded).
  Eden Prime's heaviest cells: (-31000, 145000, 900) and (-33000, 147000, 400), 4,100 draws. The Citadel (John's Save 96,
  research/50): crowds are cheap (skinned meshes 1.0-1.15 ms of render thread), the Presidium's 3,200 draws its peak.
  LE1's menus take real input (`keybd_event`, a click) with the game window in front; posted keys reach them only as Enter. Live render levers
  (`plugin/RenderLevers`, [research/32](research/32-ue3-vr-performance.md)) in `[Performance]` of `ASI\LE1MEVR.ini`:
  `sharePass` (**default 5 since 2026-11-05**, the owner: "the dev settings should be default"; 1: the second eye renders
  on the first's scene renderer, no second visibility; 2: as 1
  but the second eye is a replay of the first's recorded D3D11 calls with the view's bytes substituted,
  `plugin/DrawReplay`; **3** ([research/37](research/37-single-pass-stereo.md), 2026-10-25): the second render keeps
  its Umbra resolve (two Draws with one resolve deadlock the game thread in Umbra's command ring) but its pass
  functions return at once and its finish replays the first eye's tail with the translated view-projection replaced
  whole by `T(pvt2 - pvt1) x TVP2` (the eye lives in every draw's LocalToWorld, not in the per-view matrix); a correct
  second eye at 10.9 ms against 11.4 with both engine renders at the heaviest cell: the recording costs what the
  replay saves (the recorder holds references in a generation set, holds none for samplers, shaders and state objects,
  and records from the tail mark, 2026-10-26; the probe's "before the wait" step counted the present path twice under
  the early frame wait until the same day); **5**: one FViewportClient::Draw a frame (Halcyon's second Draw skipped through `g_oneDrawStereo`,
  pass 0 recording what pass 1's view would be, `MevrBridge::RecordPass1View`), the first render recorded and replayed
  in its own finish hook with the second view synthesised in the host (a scene render into another target than the eye renders', a
  SceneCapture2D's, takes no eye index and runs untouched, counted as a capture in the levers line, 2026-10-27): the
  engine's own right eye to within temporal noise, 9.1 ms against 11.4 (20%) at the heaviest cell, `replayInverse = 0` drops the inverse-matrix pair; **each eye
  renders on its own frustum** (`oneDrawWindow = 0`, the default since 2026-11-07: on the symmetric window, mode 1, the
  owner's QA saw whole meshes drop out frame by frame in both eyes, a floor piece at Eden Prime's fires and the arms and gun
  after a look up and back, gone with the eye's own frustum, research/37's 2026-11-06 section); `oneDrawWindow = 1` is the
  symmetric window (an object only in the other eye's outer wedge then stays visible, 24% of each eye's rendered columns
  never shown); `eyeScissor = 1` (2026-10-26, off by default) scissors each eye's scene draws to the columns it shows with
  the occlusion queries exempt, through scissor-on clones of the engine's rasterizer states, which keep scissoring off:
  worth 1% of GPU at the heavy cell, since the one render's visibility needs depth over the whole window and the cell
  is draw-bound; research/37's 2026-10-26 section, with the vtable re-entrancy lesson); while no record of
  pass 1's view matches the rendered one for 3 frames (the intro's cine camera after a level load: a view edited after
  pass 0 recorded it) the host clears `g_oneDrawStereo` and Halcyon's second Draw resumes until 30 frames match again
  (log `one Draw: ... Halcyon's second Draw resumes`, the levers line's `its health:`); **the second eye's screen-space
  matrices** (research/37 "the right eye's shadows slide with the head", 2026-11-11; `replayScreenMatrices`, default 1):
  `ScreenToShadowMatrix` and `ScreenToWorld` are CPU-built from the first eye's view (`S x Inv(TVP) x R`), so every pixel
  shader the game creates is read for them (its RDEF, `core/d3d11/ShaderReflect`; `[MEVR]` seam in Halcyon's
  CreatePixelShader hook, `MevrBridge::NotePixelShaderCreated`) and the replay rewrites them before such a draw with
  `C x M1` (`core/vr/ScreenMatrix`, unit-tested, and a WARP replay test), the first eye's bytes put back after; the levers
  line's `screen-space matrices:` counts and its ScreenToWorld self-check; **the engine's 4 MB dynamic
  vertex and index rings wrap (a DISCARD map) inside the recorded tail** on 4-5% of quiet frames and far more in combat,
  and the draws before the wrap would read the post-wrap contents in the replay (the strobing right eye of the first
  headset session: the fog quad drawn from garbage): the recorder copies such a buffer on the GPU into a shadow just
  before the discard and the replay binds the shadow for those draws (`large buffers discarded inside the tail: N frames
  (M discards, K shadowed)` in the levers line; an unshadowed one blocks the frame); the recording's 1.1 ms
  is 33,000 hook entries a frame, not copies (its maps are 17 KB a frame; the 7.7 MB are UpdateSubresource's). **d3d11
  keeps a vtable per context and swaps its draw, clear, copy and dispatch entries between variants of each method as
  the context's state changes**, so a hook in that vtable or on one variant's body misses calls: the recorder hears
  the draws through `[MEVR]` seams in Halcyon's own hooks (`MevrBridge::Record*`) and hooks the other entries inline
  per variant. **A fault on the render thread inside a hook ends that thread behind the engine's own handler and the
  game thread then waits forever** (no crash, no log line but the first-chance one `CrashBreadcrumbs` now writes, three
  per address): after `FSceneRenderer::Render` returns, the renderer's views are freed, so read them inside the render
  (a pass or finish hook) or at the deleter, and wrap render-thread work in SEH), `umbraQueryWait` (0: the Umbra resolve never spins for a query result), `pCoresOnly`,
  `perEyeOcclusion` (**default 0** since 2026-10-24, research/35 attempts 34-37: the frame's second scene render gets its
  own copy of the engine's per-primitive occlusion history, a 0x48-byte TSet at the view state's +0xD10, swapped in
  around it; it removed the second eye's 4-5 ms spin for the first eye's queries, but in the headset every ~10th frame
  then drew three times the meshes, and the wait only moved into Umbra's own result reads), **`umbraEyeMatrix`**
  (default 1, attempt 36: Umbra's occlusion queries are drawn with the eye's matrix (+0x1D0's world-space equivalent put
  into +0x260 around `UmbraCommander::IssueOcclusionQueries`), which fixed the objects popping with head motion in the
  life-size stereo's mode 2; the engine's own occlusion boxes already used +0x1D0), **`keepBoundShaderStates`** (default 1 since
  2026-10-24, research/35 attempts 42-43: the D3D11 bound shader states the dynamic-mesh drawing policies rebuild every draw
  (ID3D11Device::CreateInputLayout each time, 300 a frame at a heavy spot) are kept alive by one extra reference through the
  RHI's own AddRef once their key (declaration, VS, PS) is constructed a second time; 15.8-16.5 -> 10.5-11.1 ms at the
  heaviest Eden Prime spot in a fresh session, ~1 ms warm; the kept set plateaus near 5,000 and memory stays flat; hazard
  noted there: a kept state outliving its vertex declaration), `minScreenRadiusPx` (**default 8 since 2026-11-04**, the
  owner; 0 measures only; attempt 45: Umbra's visible
  instances whose bounding sphere projects below that radius in pixels of a 2160-high eye are not marked visible; the levers
  line carries the size distribution; 8 px is invisible and worth 0.3 ms at the heavy spot, 32 px 0.8 ms with pop-in),
  `umbraSharedVisibility` (default 0, attempt 46: three failed forms of "Umbra's resolve once a frame", kept as the record
  of Umbra's query pipeline, which runs across consecutive resolves regardless of eye; never set it); log
  `render levers:` (scene renders per frame, each one's time with its Umbra resolve's parts, the draw replay's counts);
  `tools/perf-ab.ps1 -Key <key> -Values a,b` alternates one and captures each; `tools/eye-diff.ps1` compares one
  frame's two eyes call by call (run it first: it says whether the replay's substitution covers the eye's constants).
  There is no depth pre-pass to skip: `0x76C1D0` is the base pass (research/32).
- **Call trace:** `tools/console.ps1 "mevr calltrace 10 drawprimary fireweapon -canfire"` logs every script call (with its
  caller, the frame's Node) and ProcessEvent whose function path holds a word and no `-word`, for that many seconds, at most
  600 lines (`game/call_trace`, `call trace:`): how to find which route the game takes. Nothing while off.
- **Console:** `tools/console.ps1 "UMBRA OCCLUSIONCULLING"` writes `console.request`; the mod (`game/ConsoleRequest`,
  hot-reloaded) runs each line through `PlayerController.ConsoleCommand` on the game thread and writes what it
  printed to `console.result` (log `console:`). Flat or in VR, wherever there is a local player: A/Bs without a restart.
- `testloop.status` (JSON, once a second): recording, replay, last snapshot, `framesRunning`.
- **The request files are a development-build feature** (since 2026-11-04, `core/DevChannels`, docs/release-checklist.md):
  the hot-reload build reads `console.request`, `snapshot`/`record`/`replay`/`perf`/`eyediff.request`; the players'
  (monolithic) build ignores them unless `[Debug] requests = 1` in `ASI\LE1MEVR.ini` (so set it when testing a
  `build-mono` deploy with these tools). Its classic menu has no replay, its open-ended recordings stop after 30 minutes,
  and it keeps the newest 2 GB of snapshots, 512 MB of recordings and 256 MB of perf captures (`[Debug] snapshotsMB`,
  `recordingsMB`, `perfMB`; 0 no limit; development builds keep everything). Halcyon's `MELEVR_Log.txt` over 16 MB moves
  to `MELEVR_Log.prev.txt` at a launch (`[MEVR]` in its logger). The mod's status block (heartbeat plus every module's
  `LogStats`) comes every 30 s in the players' build, every 5 s in development builds (`[Debug] heartbeatS`, read once).
- **After a crash:** read `%LOCALAPPDATA%\MEVR\crash-breadcrumbs.txt` (the one before is `.prev.txt`; the same text
  is at the end of `LE1MEVR.log`). It holds the exception, the registers, the native stack, the script frames
  (FFrames) on the faulting thread, and the last ProcessEvents, script handler calls and mod writes, with names
  (research/36). The unhandled-exception filter writes it once per process; handled AVs don't write it. **A game that just
  vanishes** (no report; Windows' Application log has an APPCRASH): the game ends some faults its own way, past the filter, so
  the first-chance handler writes the same report to `crash-firstchance.txt` (`.prev.txt` before it) when the game's own code
  reads or writes a null-ish address, the first time at that address, at most 3 a process (2026-11-05: leaving the Mako ended
  the game three times at `MassEffect1.exe+0x307120` reading 0x0 with no report; not reproduced on the fake headset).
- **Console commands:** `tools/console.ps1 "<command>" ...` runs them through the local PlayerController's
  `ConsoleCommand` (`game/ConsoleRequest`, mod side) and prints the output. `tools/console.ps1 pause` freezes the
  world but keeps rendering, which holds a scene still for snapshots and A/B captures.
- Needs a running VR session (Halcyon only runs frames between READY and STOPPING). Not focused
  (headset off the face, VISIBLE) is fine: replay drives the view and controllers. SYNCHRONIZED or
  asleep: no eye images (`shouldRender` false) or no frames at all. See notes/next-vr-session.md.
- How it hooks in: one seam in Halcyon's `ResolveSessionFunctions` (`MevrBridge::
  WrapSessionFunctions`) wraps `xrAcquireSwapchainImage` / `xrReleaseSwapchainImage` (copy each
  image to staging before release, only while a snapshot is armed), `xrEndFrame` (the layers) and
  `xrLocateViews` (record the head; substitute it in a replay). Our quads report their images from
  `HalcyonOverlays` (HUD, reticle, wheel). Staging copies are mapped 2+ frames later and converted on a
  worker thread.

## Gotchas

- **The long forms live in [docs/knowledge/gotchas](docs/knowledge/gotchas/index.md)** (OKF, since 2026-10-30, after
  motion blur bit a third time under a third name): symptom, cause, check, fix in place, the dates each bit. Read it
  when something looks familiar; add the date when it bites again. The bullets below are the short forms.
- **The runtime limits swapchains** (XR_ERROR_LIMIT_REACHED, -10, past 16 a session on SteamVR whatever their size, `tools/swapchain-probe`; Halcyon holds 4; 2026-11-06:
  the calibration's targets, then the omni-tool's rail, the sights, the galaxy map and eight more went missing one after
  another, each owner having given up for the session): **make every swapchain through `plugin/Swapchains`** (`swapchains::
  Create` with an `evict` that lets go and redraws when made again; rules `core/vr/SwapchainBudget`, unit-tested): a refusal
  frees ours not shown for a second at that frame's end and the owner asks again next frame (else every 2 s; the calibration's
  are Essential); never latch a refusal for the session; share one swapchain between a quad's looks. Log `swapchains:`
  (every live one at a refusal), snapshot `"swapchains"` (gotchas/openxr-swapchain-limit); test with `[Debug] swapchainCap = N`
  (ours past N refused as the runtime would; checked on the fake headset 2026-11-06).
- **Nothing waits in the ExitProcess hook, and the game's static locks are never deleted** (research/36 "The fault at
  quit", gotchas/quit-time-fault-in-a-deleted-lock): the game's teardown destroys a thread library's global mutex
  (exe+0x1BA22C0) under its running worker, so any wait in the hook (the mod's shutdown 2026-10-25, the voice joins
  2026-11-05 to 11-13) crashed every quit at ntdll+0x1A12D. `plugin/KeptLocks` skips deleting critical sections in the
  exe's image; the hook ends the process with TerminateProcess; a fault after `crash::NoteProcessExit` goes to
  `crash-exit.txt` (no crash offer, no APPCRASH). Thread joins at unload: `host::StopWorkersForUnload`, detach only.
- **A file just written is busy for a moment** (antivirus): a rename, replace or delete of it fails now and then with error 5
  or 32. The installer's file steps go through `Retrying` / `RemoveFile` (`src/install/Manifest.cpp`); mevr-tests failed 3 runs
  in about 80 until 2026-11-06 (gotchas/fresh-file-busy-for-a-moment).
- Don't `cd` in Bash tool calls; it moves the session's working directory. Use absolute paths.
- An inline `python - <<'EOF'` loses one backslash of every pair (the Bash tool); write scripts with backslashes to a file.
- `Windows.h` macros eat ordinary names (`SetProp`, `far`, `near`, `min`, `max`): don't name ours after them; build `build-mono/` too.
- **Our settings file is `%LOCALAPPDATA%\MEVR\settings.ini`, one for the three games, the host's and the mod's** (since
  2026-11-18, the owner: "Yes, share them"; research/25 section 20, `core/vr/SettingsKeys` + `core/vr/SettingsFile`;
  `engine::SettingsFile()`, the host's `MevrBridge::SettingsPath()`/`mevr::host::SettingsPath()` return the file in use).
  `[<section>]` is the three games'; `[<section>.LE1/.LE2/.LE3]` overrides the keys it names for that game. **A per-game key is
  a rule, `PerGame()`** (performance levers `[Performance]`/`[SystemSettings]`/`[Upscale]`, `[Debug]`, `[Display] eyeSizeSet`,
  `[Menu] controlsShown`, `[Body.Shepard]`, `[Arms]`, `[Calibration] use`/`eye`/`grabOffset`, paths): a writer sends it to its
  game's section, every other key to `[<section>]` and out of the games' sections (a change in one game's menu reaches the
  three). **Read with `vr::settings_file::Load`** (the mod: `ini::Read` plus this game's sections) **or `Int`/`String`/`Section`**
  (Win32's signatures); **write with `Write`/`Apply`/`Append`** (one `.tmp` moved over the file, a named mutex; a defaults block's
  per-game keys routed): never Win32's profile API or `std::ofstream` on it. The game's old `<exe dir>\ASI\<GAME>MEVR.ini`
  (`engine::GameSettingsFile()`) made it once at host attach (ME1's the base; a value ME2 or ME3 had differently stays that
  game's own, logged `settings: [X] k: the three games keep ...`), is marked `[Settings] shared = 1` and stays for an older
  build; a key changed in it later (a tool's, by hand) applies to that game alone (the host's inbox, every 2 s; copies in
  `%LOCALAPPDATA%\MEVR\settings-taken`); `[Debug] shared = 0` there keeps a session on it alone (the sequel runner's minimal
  files); a shared file there but unreadable leaves the session on the old file, never written. Folders next to the ASI come
  from `engine::AsiDir()`, never the settings file's folder. **The parsing rules (`core/Ini`):** names case-insensitive, the
  first section and key win (as Win32), a UTF-8 BOM stripped, UTF-16 decoded (`Append` writes a UTF-16 file in UTF-16). Numbers in and out
  through `ini::Number` / `ini::Fixed` / `std::format` (`std::from_chars`/`to_chars`), never `strtod`/`sscanf`/
  `%f` (the C locale). Paths to text: `ini::Utf8(path)`, never `path.string()` (it throws for characters outside the
  ANSI code page, e.g. a Cyrillic folder); RmlUi opens files through our UTF-8 file interface (`menu/MenuUi`). An
  unwritable settings file: the mod warns once and retries every 10 s; our menu shows "Can't save settings" in its rail.
  Halcyon's own readers (`vr_config.cpp` `sscanf %lf`, `fprintf %.3f`, `xr_session.cpp` `atof`) still use the C
  locale, harmless while nothing calls `setlocale`.
- **New engine access goes through our reflection layer `src/ue3/`** (research/34): `ue3::ClassRef`,
  `FieldRef`, `FunctionRef`, `ue3::Params` + `ue3::runtime::Call`. LExSDKv2 is being removed (licence);
  don't add new uses of it. The mod's start logs `reflect: N of M checks agree` and writes
  `%LOCALAPPDATA%\MEVR\reflect-check.json` (our layer against LExSDKv2, while both exist).
  Since stage 2 no `src/game` file includes LExSDKv2: the player's shared handles are in `game/Player`,
  hook blocks are read through parameter handles (`FieldRef{functionRef, "ReturnValue"}`), engine
  strings through `ue3::memory` (`OwnedString`, `FreeString`), and every game's all-game reads through `ue3` (LE2's
  since 2026-11-14, LE3's since 2026-11-16; a module comes to a sequel by `Ready()` to `Up()` and
  `ue3::kEveryGame` handles, research/le2-engine-access-discovery.md). Every class, field, function or parameter you resolve
  needs a row in `engine/ReflectCheck`; a failed lookup stands the feature down with a log line. `IsAlive` is safe on a
  pointer whose memory the engine gave back (a guarded read of the header, 2026-11-10: a hot reload eight levels after the
  flow module kept its conversations ended the game); a kept object pointer is still checked with it before every use. **But
  IsAlive says yes for another object at the same address** (a load frees the object, the engine reuses its memory and GObjects
  slot): an object you will write later is kept as a `ue3::Kept` and written only through `Live()` (alive and still the same slot,
  class and name), and a `FieldRef` refuses a class's field on an object of another class (`reflect: field X.Y refused on ...`,
  once per field); CameraShake's put-back into such an object crashed ME2's third same-map reload (2026-11-19,
  research/le2-reload-crash.md, gotchas/kept-pointer-another-object). A level torn down under a scene (a save's load) leaves
  freed pawns in the world's pawn list whose `NextPawn` is garbage: walk it with `LivePawns` (game/ConversationWorld), which
  stops at the first dead entry (a record's bystander list read 0xFFFFFFFFFFFFFFFF there and ended the game, 2026-11-12).
- **ProcessEvent skips any native with an opcode of its own** (`UFunction.iNative` != 0: `Trace`, `Destroy`, `SetLocation`, `SetOwner`...):
  `ue3::runtime::Call` clears the index for its call, so always call through it (gotchas/process-event-skips-opcode-natives).
- **Never call LExSDKv2's generated function wrappers** (e.g. `USceneCaptureComponent::SetFrameRate`).
  All 5,301 LE1 native wrappers do `FunctionFlags |= ~0x400` (meant `&=`), which permanently sets
  every flag on that UFunction. Find the UFunction yourself and call ProcessEvent directly.
  Class layouts, `StaticClass()` and `IsA()` are fine.
- **Never write Shepard's `Camera` or `God` bone** (VRIK): LE1's camera hangs off them through
  `SpaceBases`, so the view would follow the body (research/18). `engine/BonePose` skips them
  (`Request::keep`); any whole-body move must exclude them (research/14, "Camera hook bones").
- The exe's `.text` is encrypted on disk (EA DRM). Check RVAs statically with
  `tools/verify_rvas.py` (`.pdata` function bounds); byte checks only work in-process. The host
  saves the decrypted `.text` once per exe build to `%LOCALAPPDATA%\MEVR\dump`, at attach before
  any hook patches it (the `.txt` lists starts other ASIs already patched);
  `local-tools/splice_text.py` (gitignored, never published: it rebuilds a decrypted copy of the exe) turns it into
  a disassemblable copy.
  Local research data: never commit or share dumps or spliced exes.
- **Read native code with Ghidra, not dumpbin:** `tools/ghidra/decompile.ps1 0xC621E0` (RVA,
  `exe+0x...` or a name; `-Search`, `-Rename`/`-Comment -Record`) prints C, callers, callees and
  vtable slots. Setup and the MCP server: [tools/ghidra/README.md](tools/ghidra/README.md). One
  process at a time on the project: each session's MCP server opens it at its first call and closes it after 10 idle
  minutes (`tools/ghidra/mcp_server.py`, since 2026-11-26), so a "locked" answer means another session or decompile.ps1
  has it now; the next call tries again (gotchas/ghidra-project-held-by-an-idle-session).

- Windows PowerShell 5.1 turns native stderr (e.g. git progress) into errors under
  `$ErrorActionPreference = 'Stop'`. Check `$LASTEXITCODE` instead.
- msbuild isn't on PATH; use a VS developer shell or CMake.
