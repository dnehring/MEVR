<!-- SPDX-License-Identifier: MIT -->
# Halcyon's renderers inside our host

The three games' VR renderers (Halcyon's, linked into the host), their keys, menus and seams, and what the host adds to each. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## LE1: Halcyon's renderer in the host

- Since 2026-10-08 LE1's VR renderer is Halcyon's (`src/halcyon/le1`, built as the `halcyon-le1`
  static library and linked into the **host** ASI, so it isn't hot-reloaded). It owns OpenXR,
  Present, stereo (two renders per present), first person (K), head look and its ImGui menu.
  Its log is `%LOCALAPPDATA%\MELEVR\MELEVR_Log.txt`; its settings are `MELEVR.ini` in
  `Binaries\Win64\ASI`. Its keys: R recenter (or double-click the right stick), K first person; its
  `menuKey` (`220`, `\`, in our deploy; upstream Insert) now opens **our** menu (docs/systems/main-menu.md), and Ctrl or
  Shift + `\` its own. Our own VR hotkeys are off on LE1. All of its key polls (menu key, R, K, P, profile keys)
  count only with a window of the game in front (`[MEVR]` seam `MevrBridge::KeyDown`; a `\` typed in Discord
  opened our menu). The menu names keys by the layout (`GetKeyNameText`: `\` is `^` on a German keyboard).
  Its `MELEVR.ini` save (`vr_config.cpp WriteIniFromSlots`, `[MEVR]`) writes a `.tmp` and moves it over the file,
  and is refused for the session if the file existed but couldn't be read at launch (it would put code defaults
  over all four profiles).
  Recenter is yaw-only as upstream, except that a recenter the player asks for also removes a badly
  tilted base space (rolled past 90 degrees, or tilted past `recenterTiltDeg` for 1.5 s: SteamVR's
  upside-down start; [MEVR] `RecenterOrientation`, `core/vr/Recenter`, log `[MEVR-RECENTER]`).

## One supported renderer configuration

- **One supported renderer configuration** (2026-11-09, the owner: players get the life-size first-person experience only):
  `MevrBridge::ModernBaseline` (`[MEVR]` seam after `LoadFromIni` and `LoadProfile`; also the menu's Reset) pins Stereo 2
  (no mono, AER, DIBR or old SBS), `sfr2Metric`, `sfr2MetricEyeFrustum`, `sfr2MetricDepth = 1`, `questFovMatch`, `vrFovFillEnabled`,
  `leanEnabled`, `lookSensitivity = 1`, `menuFlat`, `galaxyFlat`, `fpEnabled`, `fpHideHead`, no head aim, `decoupledPitch`,
  no depth-pop key, whatever MELEVR.ini says (log `halcyon bridge: the MEVR baseline`); a changed mode rewrites the game's
  render size for the next launch. Our menu's Advanced has no rows for them (tabs Tracking, Performance, Graphics, Game UI,
  Profiles, Diagnostics). Only the classic menu can still change them live, for that session.

## Halcyon's own menu

- **Halcyon's own menu** is the developer fallback: Ctrl or Shift + `\` (no longer a row in our menu since 2026-11-09;
  both thumbsticks held no longer open it). It takes the pad (Touch merged in as
  Xbox pad 0: left stick/d-pad, A, B; upstream never set ImGui's `HasGamepad` backend flag, so pad nav
  was dead until we did) and our laser pointer (`src/plugin/MevrMenuPointer.cpp`: a controller's aim ray
  on the menu quad, world-locked by default (`worldLockedPanels`, `src/plugin/WorldPanels.cpp`), is the
  mouse, trigger clicks, right stick scrolls). Our tab there, "VR hands" (`src/plugin/MevrMenuTab.cpp`),
  edits `[Hands]` and `[Squad] wheelStick` in our settings file (the mod re-reads it) and writes the arm-length
  sample (`[Arms] measureRequest` counter plus grip/head positions; `armLengthM` is shown if present).

## LE3's host renderer

**LE3's candidate host now integrates Halcyon's ME3 renderer** (`src/halcyon/le3`, `MEVR_WITH_HALCYON_LE3`;
[foundation and remaining gates](../../research/le3-renderer-integration.md)). It reuses controller/floor/pad/test-loop services;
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

## LE2's host renderer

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

## ME2 on an HDR display; our quads and the UI on ME2

**On an HDR display (this machine's) ME2's swap chain is R16G16B16A16_FLOAT in gameplay**, whatever `DesiredRange` says;
Halcyon's ME2 renderer assumes 8 bits (its eye copies did nothing: black or stale eyes; no SFR left eye, no UI treatment):
`plugin/EyeCopy` draws such a frame into the eyes, and `[Colour] hdrDisplay = -1` in `ASI\LE2MEVR.ini` answers the game's
`IDXGIOutput6::GetDesc1` SDR so it stays 8-bit (LE2's default, an interim stop gap the owner approved 2026-11-14 until
native HDR works, research/le2-hdr.md; ME1 answers SDR by default too since the same evening; research "The black eyes",
gotchas/me2-float-swap-chain). **When the game goes float anyway** (`hdrDisplay = 0`, or an output the hook missed while
Virtual Desktop streams: the owner's flat ME2 of 2026-11-29), ME2 and ME3 composite each pass into a float target of their
own and draw the backbuffer once a present, so the same-frame stereo's first eye was never captured (ME2 "0.0000 m apart",
ME3 `CAPTURE_STALL_MONO`). Since 2026-11-29 both trees' `[MEVR]` d3d_capture learn that target as the final draw's source,
count its draws as the backbuffer's, copy it raw as pass 1 opens and run the game's own final draw again on the copy into the
left eye (`MevrLearnFrameTarget`, `MevrFloatFinalDraw`, `MevrFinishFloatPass0`; research/le2-hdr.md section 9). The game
draws its UI into that same target (ME2 once per pass), so `IsUiDrawNow` accepts it by pointer, the HUD panel's "after the left
eye" counts from pass 0's raw copy, a float UI target gets an 8-bit panel, and the panel's blit undoes the HDR UI shaders'
dimming (x 1/0.757; research/le2-hdr.md section 10: the owner's "double vision" of the HUD, 2026-11-29). An 8-bit
frame is untouched. ME3's runs set it with `prep.ps1 -PreviewHdrDisplay 0` (ME3 decides at startup). ME2 snapshots also
save each eye's source and the eye right after the copy. Our quads
reach ME2's frame through `MevrBridge::OverlayLayers` (me2_xr.cpp before xrEndFrame; the vignette, the HUD panel and the
hand reticle, with `plugin/Swapchains` in both hosts). **ME2's UI is on our body-locked HUD panel** (2026-11-14,
research "Step 4"): `[MEVR]` `MevrHudPanelDraw` in d3d_capture.cpp's three draw hooks sends each SFR UI draw to
`plugin/HudPanel` (the panel's core, shared with LE1's HalcyonOverlays; the reticle is `plugin/HandReticle`); ME2 draws
the HUD twice a frame (once per Draw), both batches go to the panel, the later replacing the earlier; PcHud's per-element
moves stand down while it does (`PcHud::SetAuthoredLayout`). What's left of M2: research "What is left of M2".

## The dev hotkeys of our own renderer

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
