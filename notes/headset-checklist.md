<!-- SPDX-License-Identifier: MIT -->
# What still needs testing in the headset

- [ ] 2026-12-12 **First-person attention**. After scripted checks, move beside a held speaker and behind them.
  Their body should stay in its authored pose. A nearby free speaker should still follow you after the usual delay.
  Check a line addressed to another character for unwanted attention to the player.

- [ ] 2026-12-10 **ME2's galaxy map: where it sits and how high** (reports 2026-12-10-203117-LE2; commit 8e48a1da): walk up
  to the CIC console from different spots and open the map a few times. Expect the map on the projector each time (never metres
  off), its centre about 14 degrees below your eyes as in ME1, not down at your feet. Too high or too low: `[Galaxy]
  windowDropDeg` (14; larger is lower, 90 as the game has it). The log's `the window raised N m` line says what it did.

- [ ] 2026-12-11 **ME1's floors without the planar reflection** (commit 220c0668; `[Performance] planarReflections` 0 on
  ME1): in C-Sec's hallway by the waiting chairs (STA30_03A) and on the Presidium's tiles, each eye shows the same floor (no
  reflection that differs between the eyes), and no floor is tinted green. A faint, blurry sheen may stay: the floor
  material's own, the same in both eyes. `planarReflections = 1` in `[Performance.LE1]` brings the game's back for a compare.
- [ ] 2026-12-13 **DLSS through the plugin** (0.5.5: `ASI\ngx\MEVR-DLSS.dll` beside the ordinary host, docs/systems/
  installer-and-release.md): install 0.5.5 with DLSS over a 0.5.4 DLSS install (Setup's Update), on ME1 and ME2. Expect the log
  `DLSS plugin: dlss-1 (0.5.5)`, the DLSS rows in Display > Image quality, Full eye and Fixed foveated looking and timing as in
  0.5.4 (same Halton jitter, same frame time), and with the plugin removed the rows gone and the game rendering without DLSS.
- [ ] 2026-12-24 **ME3 Rannoch: the ride on the gun** (research/le3-mounted-guns.md section 17; ridden on the fake headset): as the
  Geth ship flies, take both handles, swing the gun and fire. Do the handles stay under your hands while it turns and banks, and is
  the ride comfortable? At its end the talk with Legion should come up at once. Expect the view to smear outwards when something
  explodes near you (the game's own radial blur): say if it bothers you.
- [ ] 2026-12-24 **ME3 prologue: the balcony that collapses, first-person scenes on** (docs/systems/conversations-world.md
  `worldReachJoins`; played on the fake headset): the view goes down with Shepard under one dip and stands on the ledge where he
  gets up; you walk on once the scene ends. Is one dip for the whole fall right, or is a second look on the way down missed? At the
  wounded further on: the walk never waits for good while you push toward Anderson.
- [ ] 2026-12-20 **ME3 prologue: the last stand's climbs** (docs/systems/input-and-movement.md "ME3's double A", gotchas/
  second-search-loses-the-approved-slot): at the barrier after the second ladder (`BioD_ProEar_400`, `CoverLink_7`), a double A
  where "Climb up" shows climbs (log `the climb at CoverLink_7 slot N locked on the slot's own path`, then `began the game's custom
  action 33`); from a step away too. Claude can check it on the fake headset first.
- [ ] 2026-12-20 **The gestures' marks on the arm, every game** (docs/systems/powers.md "The gestures' marks"; needs a host
  redeploy, HostServices v59): with Biotics (or Tech) equipped, beside each badge a faint head traces the motion that casts it
  every 2.2 s (rising a lift, dropping a slam, along the forearm a push, back toward you a pull; a ring for the open hand, a filled
  dot for a fist; the shield's ring swells). Is each direction clear at a glance, and does the motion stay out of the way? `armGestureMarks = 0` takes them away to compare.
- [ ] 2026-12-21 **ME3: the game's own power icons on the wheel and the arm** (docs/systems/powers.md "ME3 since 2026-12-21"; needs
  a host redeploy): every power shows its ME3 icon, not a hexagon (a few seconds into the first level on a first run: the log says
  `game art: 1 of 1 movies cached`, then `power wheel: ...: the game's icon, frame N`). Claude can check it on the fake headset first.
- [ ] 2026-12-20 **ME3: Biotic Charge from the fist push** (research/le3-powers.md "Biotic Charge: the pre-check read last
  cast's aim"): with Biotic Charge on the fist push, a punch toward a hostile in plain sight charges (log `fistpush ...: Biotic
  Charge at SFXPawn_...`); one at a hostile behind cover is refused with `the game's CanUsePower said no (the Charge wants a
  hostile in sight ...)`, not the old `guard refused`. Claude can check it on the fake headset first.
- [ ] 2026-12-21 **ME2/ME3: climbing from anywhere along a ledge** (docs/systems/input-and-movement.md "A slot is reached along
  its ledge", research/81 9.9.6): a double A between two climb slots, or up to about 1.5 m from the ledge and 75 degrees off it,
  walks Shepard to the slot and climbs; the cue shows there too. Judge whether the walk feels too long, and whether the cue now
  shows where you would not expect a climb. Claude alone: the step's log lines on the fake headset (`me3-crossings.ps1`).
- [ ] 2026-12-20 **ME3 prologue: the tutorial barrier's vault and the biotic punch** (docs/systems/input-and-movement.md,
  weapons.md "The reach"): on Earth past the first ladder down, a double A at the barrier by the tutorial husks vaults (log
  `traversal LE3: double tap: MantleCover(CoverLink_10 ...) began the game's custom action 31`, or the new `turned back` /
  `began nothing at` lines say why not); at the melee tutorial's husk, the right fist's punch at arm's length lands (log
  `melee: ... -> ...; target SFXPawn_Husk...`, no `no enemy within 2.0 m`).
- [ ] 2026-12-09 **Capture hold, in passing** (research/128 section 9; `[Performance] captureHoldM` 100 on ME2 and ME3): no
  session of its own. When ME2's Freedom's Progress ends in the Illusive Man's call, or ME3's prologue walks back past the
  hearing room, the reflective floor looks right from the first frame (no wrong or frozen picture on it). If it ever does,
  `captureHoldM = 0` in `[Performance.LE2]`/`[Performance.LE3]` takes the hold out; tell Claude where.
- [ ] 2026-12-05 **ME1's start-up** (report 2026-12-04-145137-LE1; commit 0e16acda): launch into the title with `[Stereo]
  dlssSr = 1`. Expect: the runtime's own view while DLSS sets up (no black app frame; log `stereo DLSS: ... front-end setup`
  before Halcyon's `xrBeginSession`), the logos and intro movie on the 3D cinema screen with its backdrop (no near flat panel),
  the title taking over in place with no fade, no audio stutter. With LEBinkProxy about 2 s at a few frames a second remain (the
  mod's hooks through its unpatched MinHook, 60-125 ms each); with MEVR's own loader the fake headset measured the title 1.5 s
  and a steady rate 2.5 s after the first frame (2026-12-05).
- [ ] 2026-12-03 ME2's galaxy map and CIC (research/le2-galaxy-table.md "The owner's headset session, 2026-12-03"; session
  "me2 lighting and galaxy map"): the CIC near the projector keeps the game's grade on foot (no overlit stretch); the map's disc
  about ME1's size (4.2 m from a few metres away, smaller from the platform's edge, its near edge never under you); flying the
  Normandy past a relay no longer goes cross-eyed. Depth of field stays on through the map (the motion-blur guard; Claude alone on the fake headset: no render-thread fault at
  `MassEffect2.exe+0x98C25D`, session `20261203-021251-914-LE2-galaxyfix`).

- [ ] 2026-11-30 **Hand contact: the model's own surface and the world** (lane HC0; research/104 sections 11 to 14, T62). Build:
  run MEVR Setup (or `mevr-rig contact fit-all` by hand: `tools/rig/README.md`) so `%LOCALAPPDATA%\MEVR\rig\<GAME>\contact-shapes.bin`
  exists; `mevr contact people` should name each person near "tier A". In the headset: (1) put your hand into a woman's chest
  and hip (Miranda, Samara, Tali, an asari) and a krogan's chest and hump: the hand should stop at the skin, not the bone; say
  where it still goes in (the number to give: how many cm). (2) Press an open hand to a wall, a door, a crate, a table top from
  above and sweep it along a wall past a corner: it should not pass through; say if it flickers, sticks or jumps (the patch
  cache and the sweep line are not built yet, so a fast hand may still tunnel). (3) A prop you can see that still lets the
  hand through (a railing, a pillar, a chair on ME2 or ME3): note which (the prop census says a fifth of ME2's and ME3's
  solid-looking meshes carry no collision: the plan's P6, the owner's call). (4) Frame time with 8 people near.
  `[HandContact] shapes 0` and `mevr contact shapes off` give the old bone capsules for a comparison. **Not built yet:** the palm
  turning flat to a surface, the fingers stopping and draping (research/104 section 5.1: the owner's "like Half-Life: Alyx").
  Claude alone, already: ME2 (Miranda's rigged body on tier A, a palm touching 1.2 cm in; a door holding the gun hand and the
  left hand's reach line); ME1 and ME3 not run in the game.
- [ ] 2026-11-21 per-eye depth for runtime reprojection (lane DEP1, research/78 sections 9-10; `[Stereo.LE1] submitDepth = 1`
  in `%LOCALAPPDATA%\MEVR\settings.ini`, off by default): first the fake-headset check of section 9 (Claude alone: the
  extension, the clear sequence, `P[10]`/`P[14]`, alignment (0, 0) in `snapshot.ps1`'s output). Then in the headset, the same
  scene with and without: Quest over Link with ASW dropping frames (near hands, gun and door frames warble less on head
  translation with depth?), Virtual Desktop's SSW, VDXR's experimental DLSS-NR. Any swimming or bending silhouettes with it
  on is a wrong range or alignment.
  **2026-11-21 10:45, the owner, Virtual Desktop (VDXR), SSW always on:** the fake-headset check passed (research/78 runs
  5-6); in the headset depth on "looked fine, nothing out of the ordinary" (no swimming or bending); VDXR enabled the
  extension, 2688x2880 two-slice swapchain, every on-foot frame carried depth, ~0.4 ms GPU (resample 0.19 + copies 0.22).
  Still open: the same scene with `submitDepth = 0` (does depth make SSW better?), Link with ASW forced, VDXR DLSS-NR.
- [ ] 2026-11-21 per-eye depth on ME2 (lane DEP4, research/80 sections 8.1 and 11; `[Stereo.LE2] submitDepth = 1`, off by
  default): first Claude's fake-headset run of section 8.1 (`prep.ps1 -SubmitDepth`: the context line, the pair latch, both
  eyes `(0, 0)`), and before it ME1's run of section 8.0 (the split unchanged). Then the headset judgments of research/78
  section 10 on ME2 (Freedom's Progress), with and without.
- [ ] 2026-11-21 per-eye depth on ME3 (lane DEP5, research/80 sections 8.2 and 13; `[Stereo.LE3] submitDepth = 1`, off by
  default): first Claude's fake-headset run of section 13.4 (`prep.ps1 -Game LE3 -RendererPreview -SubmitDepth`, John_12's
  Save_0090: the context line, the scene depth's size against the backbuffer, the pair latch, both eyes `(0, 0)`, no tap on the
  galaxy capture's renderer). Then the headset judgments of research/78 section 10 on ME3 (the Citadel hub), with and without.

- [ ] 2026-11-12 live controller overrides (research/25 section 14): under the collapsed Advanced calibration
  group choose each hand in turn, enter Adjust live, and use only the opposite controller. Confirm the real hand
  and held gun stay visible and update immediately for all six axes, with trigger fine adjustment and stick-click
  reset. Verify menu pause temporarily releases and returns, no movement/firing/holstering/melee occurs, and floor
  lock remains aligned seated and standing. Check Done persistence after restart versus Cancel rollback, untouched
  other-hand/height/guided values, tracking loss with held input, profile/session changes, world-mode changes,
  renderer failure and both-stick cancel. Confirm the panel sits clear of the selected hand in both eyes. Do not
  treat the offline preview's stand-in background as an in-game screenshot.
  Controller references: orange follows the selected raw grip, cyan the other; changing manual offsets moves
  Shepard's hand relative to the reference without moving the reference. Rotate wrists to inspect the rounded
  grip, thumb controls and forward arrow; the generic shell must not look like a required hand placement. Then
  look close/away, lose tracking independently, and leave live mode: no stale marker or remaining marker layer.
  Confirm stereo depth, readability without covering hands, frame cost, and the unavailable message on layer failure.
  Use baseline: with nonzero offsets on both hands and height, reset each selected hand in turn. Only its six manual
  values should zero immediately and remain zero after restart; height, other hand and guided measurements stay intact.
  Compare guided versus uncalibrated runtime alignment on real controllers before proposing hardware pitch presets.

- [ ] 2026-11-12 guided aiming visuals (research/25 section 13): sightless pistol pickup, stereo alignment in each
  eye, steady capture and final dot; rendering failure must not capture an invisible pistol. Rifle pickup remains
  two independent orbs: move each freely after grabbing, choose comfortable spacing and wrist angles, capture all
  targets, then compare several in-game rifles. No generic stock/foregrip or sight forces a pose during capture.
  Check seated and standing, release/re-grab, near-cheek orb suppression and redo/skip. Confirm no sights or aiming
  dot during capture, and the final dot follows the saved personal pose.

- [ ] 2026-11-12 manual calibration (research/25 section 12): seated, recenter comfortably, then try +/- 10 cm
  height and confirm view/hands move together without changing physical crouch or measured body proportions.
  Adjust each controller's position and pitch/yaw/roll independently, holstered, pistol, rifle and two-handed grip;
  check aim/reticle, support grip, holsters and wrist UI. Turn/tilt the controllers to check local offset directions.
  Reset offsets, restart, change controller profile, and rerun guided calibration: measured results stay separate,
  manual values persist per setup, reset leaves no residual shift. Check standing and seated with no floor tracking.

- [ ] 2026-11-13 character shadows off (research/37 "the correction doesn't reach the character shadows"): at the
  Presidium or any lit floor with people on it, no character shadow in either eye (Shepard's, people's), and the
  level's own lighting and shadows as before. The correction itself still fails in the headset (2026-11-13): the right
  eye's character shadows sat where the left eye sees them; check it again only once research/37 says it's fixed.

- [ ] 2026-11-09 Shepard's saved standing height (galaxy-labels; research/58 section 8): load a save, stand holstered a
  second (log `measured Shepard's standing eye ... saved`), then load again: the log names the saved value and Shepard is
  your size from the first frame, no slow resize. Swap armour (a new mesh: measured once). Seated: the same without standing.

- [ ] 2026-11-09 seated holster reach (galaxy-labels; research/19 section 12; owner builds): with seated mode and both
  a fresh profile and a tall saved standing height, draw/return pistol, cross-draw shotgun, both shoulder rifles; check
  chair arms/thigh clearance, early buzz, look-down/lean/yaw/recenter, no accidental draws while resting or aiming.
  Take/return/throw grenades with both hands, verify grenade versus holster/support-grip priority and repeat with weapon
  holsters disabled. Reload and restart after changing each seated offset/radius; standing offsets/remaps/off switches
  must survive. In a combat area use the native weapon wheel to choose Shepard's pistol/rifles from holstered, release,
  hold/release the right grip, cancel/close without a choice; verify fallback opt-out and trigger refusal. Switch Standing:
  original hip/shoulder/chest reach, height scaling, physical crouch, L3, grip-hold, powers and weapon-wheel policy remain.

- [ ] 2026-11-08 in-memory camera diagnostic (research/63, performance priority 1): with a normal build of
  the candidate, open classic VR hands calibration and confirm current camera measurements. Use trigger
  alignment after recentering, then verify the explicitly saved profile survives restart. Arm-length Save
  should still persist. Fake-headset validation checks publication and automatic-write removal; it does
  not certify the user's alignment or physical headset comfort. The private QA binary is restored after testing.

- [ ] 2026-11-08 Normandy pacing (research/63): repeat the fixed-save sweep under physical SteamVR
  and VDXR after frame-aligned instrumentation or a diagnostic-write candidate is ready. Local
  SteamVR null-headset runs at 2284x2448 and 3072x3188 expose periodic game-thread hitches but
  do not reproduce the 30-60 ms submission stalls; the fake session runs faster than its nominal
  90 Hz. Confirm the actual installed build includes conditional menu-return reset suppression.

- [ ] 2026-11-08 motion-blur guard (research/62): on a planet where nearby assets previously smeared or
  disappeared, pan slowly with AA and One Draw enabled. Check after a cinematic if one occurs naturally;
  finding a cutscene is not required for the native re-enable test, which already passed in Normandy.
  The installed guard passed forced native restore and navigator-conversation return instrumentation
  under Quest/VDXR; the owner could not judge the planetary symptom from that scene. Visual acceptance
  remains open. The combined candidate retains startup/load protection and restores the menu-return
  fallback if the guard is unavailable or sees an unknown effect.

- [ ] 2026-11-08 combined menu/VDXR/blur candidate (research/57 and research/62): launch through VD,
  confirm the rail slides to the screen's right and the omni-tool lights up, then open/close menus
  and return from a crew conversation. Confirm `skipped menu-return reapply` in the log while the
  guard is healthy, AA and sharePass 5 remain active, and compare the return hitch and slow pan.
  Combined headset QA remains pending; the earlier guard-only run did not contain the new rail.

- [ ] 2026-11-08 Virtual Desktop replay rejection (research/61): with the guarded-rearm build and automatic
  unsupported-call diagnostics, reproduce the player's natural front-end/Normandy failure on Quest + VDXR.
  Capture the normal report without changing graphics settings first; inspect caller stack and context identity
  and capture effective game anti-aliasing. Local FXAA-on testing now naturally reproduces three unsupported
  calls, first slot 51, under SteamVR at the report's dimensions (clear caller exe+0x99B277, FXAA exe+0x23ABB6).
  The fix now replays its uint clear and indirect dispatches, preserves UAV counters and avoids nested
  dispatch double-recording. WARP/hardware GPU tests and the local AA-on Normandy run pass at those dimensions
  (625 frames, no unsupported-call fallback). Check it under VDXR; compare title quads with asymmetric gameplay
  projections, verify AA remains enabled and One Draw remains active, and check for repeated jumps.
  Local native reproduction does not establish the original player's caller or headset acceptance.

- [ ] 2026-11-07 seated play (galaxy-labels; owner builds/deploys host + mod): choose I play seated at height and at crouch
  in separate runs; never need to stand/crouch, B goes back and Save/restart retains position per controller. Compare a new
  seated profile (Shepard's standing size) with one holding a known standEyeM. Lean/lower/raise the head: view moves 1:1,
  body size stays fixed, no physical crouch; L3 crouches/stands. Recenter seated, switch Standing/Seated in the menu;
  check hips/shoulder holsters, grenade chest slot, wrist target and Computer screen holds; standing calibration/crouch
  must stay as before. With no saved standing reference for his mesh yet (`[Body.Shepard]`), holster and let Shepard stand
  for about a second to settle it; it is saved for the next loads.
  See research/25 section 11; offline previews and rules tests are not headset acceptance.

- [ ] 2026-11-07 held floor lock + body bounds (galaxy-labels; source changes, owner builds/deploys): with `[Body] floorLock = 1`,
  compare arms on foot vs omni-tool rail > Computer/MenuBrowser (mode 7), moving both controllers; no height jump on open/close.
  Stand and recenter without crouching, draw/holster, physically crouch and button crouch; check world conversation/map holds too.
  Hold elbows at 90 degrees and arms out while turning right with the stick; repeat with floorLock = 0 (bounds independent).
  Check `floor lock: world UI hold start` delta near 0, `IK hold start` floor/scale, `body bounds:` per pawn/mesh after loads.
  See research/58 section 7; no build, deployment or headset result claimed for this patch.

- [ ] 2026-11-07 adversarial-review fixes (full builds/deployment pending): run the per-finding checks in
  [codex-review-2026-11-07.md](codex-review-2026-11-07.md), especially held voice through restart/drain, XR stop with floor
  lock, sprint across loads, and GPU-heavy Quest pacing with/without completed probe evidence.
- [ ] 2026-11-07 Quest pacing (quest-pacing): repeated identical loads on Meta OpenXR and SteamVR over Quest Link,
  `frameLoop = halcyon` then `full`; 30 s captures and `quest pacing:` logs/snapshot. Confirm sustained full cadence,
  refresh restored after a cycle, no blank frames or cine/menu pacing regressions; PS VR2 default regression (research/22).
- [ ] 2026-11-07 reticle fix: UNC20 holstered/drawn, exit/re-enter Mako with cockpit on (also controls/gunner); no centre cursor in either eye or mirror, aim-screen marker retained; check sniper, galaxy, cutscene, world UI and VR-off restoration with `mevr reticles` (research/44).

One list of everything that still needs **you in the headset** (tracked hands, your eyes, your comfort), compiled
2026-11-05 from every research note's open `[verify]` items. The step-by-step instructions for the older features are in
[next-vr-session.md](next-vr-session.md); the source after each item says where the details are.

**Keeping it current (every session):** when a check passes or fails, delete its line here and write the result in its
research note. When you build something that needs the headset, add a line under its area: what to do, what to look
for, the source, the date built. Items Claude can check alone on the fake headset go in the last section, not in the
player's list. Each area names the session that owns it (a first guess: each session corrects its own).

**Before a session:** close the game, deploy the host and the mod together from current main (`tools/deploy-asi.ps1
-Game LE1`); the log's `reflect: N of N checks agree` should show no disagreement. **Reporting:** say what you saw and
roughly when. A snapshot is End, or a quick tap of both stick clicks; a recording is Home. Claude reads the logs.

## 1. Newest (2026-11-03 to 11-05)

### ME1 Citadel: the left eye judders and smears on head turns (owner's reports 2026-12-20-220135/-220259/-220334-LE1)
Reported on 0.5.4+32985cac22, Quest Pro over Virtual Desktop's OpenXR runtime, sharePass 5, FSR 1792x1920 -> 2688x2880; motion
sickness. The render thread had room (89.8 fps of 90, 5.2 ms busy; the report has no GPU times) and the pose is exact
(MEVR-TAGDEPTH: mean 0.00 deg). Fake headset 2026-12-20, the same build, the report's recording looped:
1. Null driver, John02_89 (a wall by the Presidium water; session `2026-12-20_22-22-33-eyejudder`): both eyes sharp, flicker-grab
   0 smeared frames in four phases, motion blur forced on included (the native guard holds).
2. mevrfake `quest3-steamvr` (2688x2880, 90 Hz), the owner's 21:58 autosave in the Citadel Tower (STA70; the report was 5 min
   later there; session `2026-12-20_22-41-39-eyejudder2`, perf `2026-12-20_22-44-16-eyejudder-tower`): **the GPU sets the pace at
   11.02 ms median of the 11.11 ms budget (99%), p90 11.47, max 13.5**; its per-frame span (an upper bound) is over the budget in
   38% of frames, in runs of 1-4. Render thread 3.0 ms. Eyes still sharp, 0 smeared frames. Not on the fake: Virtual Desktop's
   own GPU work (encode) on top, which would push the tower past 90.
3. The owner's word (2026-12-20): not smear but judder, "almost skipping some frames on the left eye where the right eye is just
   fine". The eye-freshness probe (`[Debug] eyeFreshness = 1`, plugin/EyeFreshness: every frame a box of each eye's released
   image hashed and its motion measured; log `eye freshness:`), main 0.5.6 (8776d427 + the probe), the same tower and
   recording on mevrfake quest3-steamvr, GPU 10.99 ms of 11.11 (sessions `...23-03-18-eyefresh2`, `...23-13-26-eyestutter`):
   over ~3,500 turning frames the left eye repeated 0 times (right 2) and stuttered (a step under 0.35 of its neighbours')
   16 times against the right's 21. **What we hand the runtime is equally smooth in both eyes.** SteamVR's per-app 150% did not
   raise the render (the driver's profile and MELEVR.ini's Custom profile pin 2688x2880).
Lead: the left-eye skip happens after our submit (Virtual Desktop's compositor or encoder with the GPU at its limit: 11.13 ms
average in the owner's own session), or only in 0.5.4 (35 commits older than the probe's build). The report's planar reflections
were off (`capture hold ... planarReflections = 0`), so the floor's moving highlight is its specular/cubemap, not a capture.
- [ ] Same place on the current build (play-latest): still the left eye? (rules out 0.5.4)
- [ ] Same place, a lighter performance mode in our menu: does the judder stop? (yes: GPU headroom, fixed in the mod's defaults)
- [ ] Same place on SteamVR (Link or Steam Link) instead of Virtual Desktop: does the left eye still judder? (one runtime vs ours)
- [ ] If it does: `[Performance.LE1] sharePass` stays 5 (owner's rule); take a perf-probe capture and a snapshot pair mid-turn.
- [ ] The floor "texture that follows the headset in both eyes" near the water (220259): a reflection? Snapshot it where seen.

### Localization (2026-12-20; docs/systems/localization.md)
- [ ] Any game: Comfort > This menu > Language, pick Italiano, then Español, Français, Deutsch, Automatic: does the whole menu
  switch at once, does Automatic follow the game's language, and does any label overflow its button or row (German runs long)?
- [ ] A native speaker reads each language's pages (the Italian reporter first): wording, the game's own power names.

### Two hands: the barrel along the controllers' line (2026-12-24; research/133; docs/systems/weapons.md "Two hands on the gun")
- [ ] Fixed grip, any game, assault and sniper rifle: take the gun with the left hand and let go several times with the hands
  still: does it point where your hands point, the same on every grab, and is the turn at the grab small enough? Is the drawn
  left hand near enough to your real one?
- [ ] Calibrated: hold the rifle as you calibrated it and take and let go of the foregrip: with both hands
  on, does it point as you calibrated it? The turn from the one-handed hold remains (24 degrees on the Quest 3 calibration,
  every long gun held like the pistol in one hand, 2026-12-08): is it still too much, now that it ends in the right place?

### The gradual shoulder stock (2026-12-17; research/133; docs/systems/weapons.md "The shouldered stock")
- [ ] Calibrated, any game: hold the assault rifle and the sniper rifle with both hands, shoulder them and aim slowly left and
  right, then lower the right hand off the shoulder and back: does the gun follow without ever flipping? With the right hand
  on the shoulder, does the stock still feel planted there (it now holds only within a few centimetres of the calibrated
  point)?

### The weapon sight picture (the owner, 2026-12-08; research/126; docs/systems/weapons.md "The weapon sight picture")
- [ ] Fixed grip (Controls > Weapon drawn), any game, each controller type: draw the pistol, then the assault rifle, shotgun
  and sniper rifle, and point each at a mark without looking down the sight: does the dot sit where you expect, the same for
  all four? Move the Gun angle until the pistol feels natural; is the default within a few degrees of that (Quest 3 61, Quest
  Pro 70, Touch on SteamVR 66, PS VR2 56)? Press Use my pistol calibration: does the slider take the calibrated hold's angle?
  The log shows `calibration: weapon sight picture fixed grip: every gun's barrel N degrees below the grip` on each change.
- [ ] Calibrated: draw each long gun one-handed: does its sight come up where the pistol's does, then settle onto the rifle
  hold as the left hand takes it, with no jump? Ask the reporter (the hand offset "not something they can predict") which of
  the two they keep.
- [ ] Two hands (2026-12-11, the player's "the offset varies every time" note; weapons.md "Two hands on the gun"): with the
  assault rifle in Fixed grip, grab the foregrip ten times from different sides, then at the muzzle and near the magazine.
  The left hand should go to the foregrip and the gun should swing to line it up with your hand in a tenth of a second, the
  same way each time. While you hold, the hand shouldn't slide up or down the gun. Then the same with the shotgun, and once
  in Calibrated, where every grab should take the calibrated hold. Ask the reporter whether it now feels like other VR
  shooters.
- [ ] The sniper rifle stays still (2026-12-11, the owner's "it still visually kind of kicks out of my arm" with gun kick off;
  research/71 section 3.5): ME1, gun kick off, Running sway off; fire the sniper rifle ten times with one hand and ten with
  two. Neither the gun, the arm nor the view should jump back on a shot. Then the assault rifle the same way.

### Squad placement points where the left hand points, on every controller (the owner, 2026-12-08; docs/systems/squad.md)
- [ ] ME2 on the PS VR2, then on the Quest 3: hold Y, pick on the squad wheel, and point the left hand at the ground a few
  metres ahead as you would on the other controller: the arc leaves along the hand and its ring lands where you point, the same
  feel on both. The log shows `squad place: the arc leaves along the left hand's calibrated pointing line` once, and each order
  `(launched N degrees, hand pointing)`. Throw at a wall: the ribbon runs down it and the ring sits at its foot.
- [ ] Same check for the other left-hand pointers (commit b67c5380): raise the left arm at an enemy and the power lock's
  brackets land on the one you point at; the squad weapons' wheel picks the squadmate you point at; "Garrus, move there" goes
  where you point. Pushes should feel as before (their motion axis is unchanged).

### A drawn gun aimed from the grab (the owner, 2026-12-05; commit 87573168; docs/systems/weapons.md "Aimed from the grab")
- [ ] ME1, a fresh level: grab the rifle off the shoulder and swing it up at once: it points along the hand from the start,
  no second-long wrong angle and snap. The log shows `weapon: grip taken from a moving hand (provisional ...)` a few ticks
  after `in the right hand`, then `grip settled, N units and N degrees from the provisional one` (expect about 1 degree or less).

### The headset tour's first real run (lane tour, built 2026-12-03; research/113)
- [ ] With a build that has the Tour section installed (`tools\play-latest.ps1`), Claude runs
  `tools\headset-tour.ps1 -Tour tools\headset-tour-example.json` (or a fresh `headset-tour.py plan`) while you wear the
  headset: each stop loads by itself; the menu (both sticks) opens on Tour with "Stop N of M", the question and the five
  buttons. Say whether: the stops come up within a minute each; an `a` stop asks for your A and starts on it; Looks right,
  Next and Play again each move on (or replay) at once; Problem opens Report a bug with the stop's tag and the tour goes on
  once Send has written it; End tour closes the game and puts the saves back. Claude reads `tour\<time>\verdicts.md`.

### ME3 Miranda's re-rigged hair, body and look (session: hair-miranda, built 2026-11-19; tools/rig/README.md)
- [ ] With `MEVR_Miranda.pcc` installed (`tools/rig/install.ps1 -Game LE3`), at her Citadel apartment: her hair at rest
  looks like the game's (no stray cards, the side locks forward to the jaw), and bends and swings as she or the head moves
  (`[Hair] followBody` 0.7: how much the ends rest on the shoulders; stiffness and damping as before).
- [ ] The breasts and glutes at `jiggleIntensity` 0.5 (+-1 cm on a jump): visible at conversation distance, and natural?
  `mevr hair jiggle 0.75|1|off` for a quick A/B.
- [ ] Her warm blond highlight (`kMirandaLook`) in two lights (the apartment's window, a warm interior): right strength?
  `mevr hair param <name> <value>` live; the pick goes into `[Hair] look` or the table.

### Floor lock (session: floor-lock, built 2026-11-07; research/58 section 6 and research/30 section 8)
- [ ] After a separately authorized host+mod v34 deployment, PS VR2 standing eye 1.84-1.85 m: recenter standing and bent,
  explore/draw/holster/ADS, idle for a minute, stairs and slopes. `floor lock:` final eye height should equal live STAGE
  height; raw camera changes should be cancelled. Verify reflection CollisionHeight and PVT sign against the actual view.
- [ ] Physically crouch: one real-head drop. L3/button crouch while standing: game crouch/collision retained, no extra camera
  drop. Body-scale target stays fixed (~1.10-1.11 for the measured Shepard); heartbeat names its standing reference.
- [ ] K third person, cover, Mako, front end, menus, 3D/flat cinema and the galaxy's own camera: no floor correction.
  World conversation entry/exit and galaxy-map hold retain the corrected on-foot height, with staging and ADS still aligned.
  File `[Body] floorLock = 0` restores the former view and filtered sizing; no menu row. Old replay recordings cannot prove
  floor lock without the per-frame floor fixture described in research/58.

### Powers at the left hand (session: Biotic/tech attack targeting system)
- [ ] "I am a biotic god" mode (2026-12-05, research/120; off by default, each game): turn it on in the menu (Controls >
  Combat): does a biotic power come back about four times as fast, do a pistol and a shotgun hit where the gun points (the
  shotgun's spread visibly tighter), does Barrier hold three times as long under fire, and does it all go back when turned off?
- [ ] Biotics by gesture (2026-11-23, research/88; every game, on by default): hold X, pick **Biotics**: is the card where
  the wheel was readable and enough to learn them? Each, with an enemy in front and the left trigger held (hand off the gun):
  the hand low, palm up, raised fast (Lift on ME1, Singularity on the sequels); pushed toward it (Throw); the arm out, yanked
  back (Singularity on ME1, Pull on the sequels); high, palm down, brought down fast (Slam, sequels); the same four with a fist too (trigger and grip:
  Warp and Stasis on ME1; Charge, Reave, Nova or Shockwave on the sequels); then without the trigger the hand on the chest's
  centre and the grip squeezed (Barrier). Can you make a fist motion without the open one firing, and the other way round? Do they cast when meant, never when not (lowering
  the arm, a push's return, reaching for the gun, a grenade at the left chest on ME1)? With the hand on the foregrip, does the
  trigger still open the weapon wheel? The log's `power wheel: biotics ...` lines name each cast, refusal and held-back motion.
- [ ] Biotics thrown like a ball, and their feel (2026-11-26, research/88 section 13; every game): let go of the trigger halfway
  through a push, a pull or a punch: does it still cast, every time, and never on a trigger let go well before the motion? Is
  0.25 s (`bioticFocusGraceS`) right? Each gesture's feel on a Quest over Virtual Desktop: does the hum build before the cast,
  can you tell the nine apart (a push's smooth hum, a pull's tug, a slam's tremble, the fist layer heavier), the snap at the
  cast, the thump as the power leaves the hand (ME1 about half a second later), the focus's and the fist's clicks? Too strong,
  too weak (`haptic`)? The log: `... counted though the trigger was let go`, `... wound up to N% ... not cast`.
- [ ] Virtual Desktop's haptics, probed (2026-11-29, research/105 last section; no game running, the headset connected through
  Virtual Desktop): Claude runs `mevr-vd-haptics-probe.exe query`, then `feel` with the left controller in hand; which of the
  six narrated steps felt different (1.0, 0.5, 60 Hz, 320 Hz, half strength, the buffered taps and swell)?
- [ ] A Vanguard's punch after drawing the fist back (2026-11-29, research/88 section 14; ME2's Freedom's Progress): trigger
  and grip held, the fist drawn back and punched at an enemy: the Charge every time, never held back ("held back ... after a
  fistpull" gone from the log)? With no enemy around: the "No target" buzz, no silent "started"?
- [ ] X only selects powers on foot (tap and hold); a grip at the left chest throws on a fast release; X still works in Mako/menus/conversations; check Overkill disabled diagnostics with assault rifle drawn/holstered (2026-11-07, x-button; research/55 section 6).
- [ ] Self-cast confirmation (2026-11-07, power-confirmation; research/55 section 10): equip Overkill/Marksman with a rifle
  and pistol; find the orange target on the gun's receiver/barrel, approach to cyan, slap fast and touch slowly (0.35 s
  ring), then check the cyan flash, power name and two beats in BOTH hands. Retry during cooldown and with the gun holstered
  (right hand raised): red flash and a readable reason. Try Chest/Raise too; a closed foregrip must never cast. Targets must
  still show after more than three equips. Check target height/size, text by the hand, and one diagnostic line per attempt.
- [ ] Only a ready power shows its target; No power (2026-11-09, research/55 section 10): with Overkill equipped, draw the
  pistol and shotgun: no target on them (a slap says "Assault rifle only"); the assault rifle: the target; cast it, and the
  target is gone until the cooldown ends, then back. A hand resting on the gun meanwhile gives no tick. Hold the foregrip with
  the left hand: no target while held; let go and move the hand away: it's back. Then pick No power, the
  wheel's last tile (a struck-through ring): no target on any gun, no brackets, the game's HUD still fine; pick Overkill again.
  The log's `power wheel: Overkill's gesture target hidden: it needs the assault rifle` / `ready` lines follow the switches.
- [ ] Hold X: the wheel opens at your left palm and stays put while your hand moves. Pick by moving your hand and by the
  left stick; letting go of X equips. On a real save, powers you don't have yet are dimmed. (research/55 section 6)
- [ ] The wheel's light comes from the omni-tool on your hand (2026-11-06): with the wheel open, does the bright point sit on the
  omni-tool's display on Shepard's hand and follow it as your hand moves, and do the pulses running out to the tiles, the
  shimmer and the turning rings feel alive without being busy? The log's `power wheel: #N its light comes from the omni-tool's
  display, (x, y, z) cm from the left grip` says what it used. (research/55 "The light from the omni-tool, alive")
- [ ] How to cast it (2026-11-06): equip a power on the wheel; a card where the wheel was names it, draws its gesture and says how
  to cast it, and goes when you cast. Is it in a good place, readable, and do the drawings show the gesture (Throw: raise and push;
  Barrier: palm on the chest; Marksman: slap the gun; Unity: hand over the head)? Also the menu's Controller guide > Powers.
  (research/55 "How to cast it, on a card")
- [ ] Raise your left arm at an enemy: orange brackets lock on. Push your open left hand toward it: the power casts and
  lands on that enemy. Say whether the push (1.6 m/s over 10 cm) is too easy or too hard, and whether the brackets read
  at 5 m and at 35 m. (research/55 section 7)
- [ ] No casts you didn't mean: letting go of a grenade, a squad order or the gun with your left hand never casts.
  (research/55 section 7)
- [ ] How Shepard's arms look during the cast animation, with arm IK on. (research/55 section 4)
- [ ] Self-cast powers by gesture, the left hand open: the palm on your chest, held (Barrier, Shield Boost, Immunity,
  Adrenaline Burst); slapped onto the top of the gun in your right hand (Marksman, Overkill, Carnage, Assassination); raised
  above your head, held (Unity). Do they cast when you mean them and never by accident (a hand resting on the chest,
  reaching for the foregrip)? Tech powers (and Shield Boost, Unity, Immunity, Adrenaline Burst) show the omni-tool gauntlet on
  your left forearm while aimed or gestured: does the game also show one on the gun hand? (research/55 section 10)
- [ ] **The power VFX's bolt, every game, on by default since 2026-11-24** (research/86 sections 10.7-10.8): cast Throw, Pull
  (or Lift) and Warp at an enemy with your left hand. A charge gathers in your palm and a bolt flies to the target in that
  power's colours; Pull's and Lift's ribbon stays on the target while it floats. Is it the right size and brightness at your
  hand and at 10 m? Does it leave your palm (on ME2 the game's own projectile now starts there too)? Does it hide behind walls
  on ME2 and ME3? Any hitch at the first cast of a session? Cast with your gun out in the right hand too. (ME1's older
  enemy-effect hand, research/55 section 9, stands down while the bolt is on.)
- [ ] **Biotics round cover, every game** (research/86 section 10.10): lock an enemy, let it duck behind cover (or push toward
  one you can't see, within about 25 degrees of your hand's line) and cast Throw, Pull or Warp. Does the bolt curve round the
  side or over the top and hit? Does the curve look natural, or too wide? Does a lock that stays 3 s behind cover feel right?
  **Enemy first** (research/86 section 10.11): with the arm raised, does the marker always sit on what the push then hits (solid
  brackets on an enemy in sight, broken brackets with an arch on one behind cover, a dashed ring on a spot), on all three games?
  Is the hidden look clear at a glance, and is it steady (no flicking between two enemies)? Can you put Singularity or Stasis on
  empty ground by pointing away from enemies? (Hidden enemies sought, curved round and hit on all three games on the fake
  headset: research/86 10.10.1 and 10.11.)
- [ ] 2026-12-01 **On hold: off by default, redesign in research/106.** **The arm's cooldown overlay** (docs/systems/powers.md, research/88 section 16), every game, with Biotics (and
  Tech) equipped. Look at your left forearm as if checking a watch: (1) do the badges fade in on the arm, the open-hand powers
  along the forearm and the fist powers on the hand, readable and not crowded, and fade out as you look away? (2) Cast one: do
  the seconds count down and the arc refill (ME2/ME3: all together)? (3) The energy round the arm: does it read as biotic power
  wrapped round your arm (points, veins flowing to the hand, arcs), high enough fidelity, not distracting while fighting? Is
  22 degrees (`armLookDeg`) the right reach for the gaze, and does pointing the left hand at an enemy keep it away (the forearm
  must lie across the view)? (4) Tech: the same in orange.
- [ ] 2026-12-01 **Tech by gesture** (docs/systems/powers.md, research/88 section 15), every game, on a tech class (an
  Engineer, a Sentinel, an Infiltrator). Hold X, pick **Tech**, let go: does the card say TECH with your powers? With the left
  trigger held and the hand off the gun: (1) push at an enemy: Overload; (2) a fist punch: Incinerate (ME1 Sabotage); (3) the
  arm out, yanked back: Energy Drain (ME1 AI Hacking); (4) a fist yank: AI Hacking or Sabotage; (5) palm up low, raised: the
  Combat Drone appears; (6) a fist raised: Cryo Blast; (7) palm down high, brought down: the Sentry Turret or Decoy (ME1
  Damping); (8) no trigger, hand on the chest, squeeze: Tech Armor (ME1 Shield Boost). Does the hand glow orange, not blue? A
  Sentinel: switch Biotics and Tech on the wheel. Claude alone, already: ME2 on the fake headset (an Engineer: every motion
  cast its power at a drone, the Combat Drone too; the TECH card and the orange hand seen in the eyes; research/88 section 15);
  ME3 the same at spawned Cerberus troopers (Sentry Turret and Sabotage included); ME1 at UNC20's soldiers (Overload, AI
  Hacking, Damping, Sabotage, Neural Shock). Left for the headset: the feel, the orange hand on ME1, Shield Boost at the chest.
- [ ] 2026-12-01 **The squad's power wheel at the right hand** (docs/systems/powers.md, G64; replaces the game's own wheel on the
  right stick click), every game. Click the right stick on foot with two squadmates: the wheel opens at your right palm, the
  game paused; the first squadmate's powers down the left side, the second's down the right, each named at the top. (1) Do the
  tiles light as your right hand moves toward them, and with the right stick? Is the layout readable with many powers (ME1's
  late game: up to 8 a side, the wheel grows to 0.60 m)? (2) Light Throw or Overload with an enemy in front: does the marker
  land on it (the left hand pointing or just looking; the gun no longer picks)? Cast one of a squadmate's powers, open the
  wheel again: does its tile read as filling from the bottom (the same on the left-hand wheel)? (3) A: does the squadmate use it on that enemy, the game
  run again, the wheel close? (4) A on a cooling power or with no enemy marked: a red flash, a buzz, still open? (5) Click again
  closes it unordered; a double click still recenters. (6) The first opening of a session: one frame of about 0.3 s while
  the host builds the wheels' fonts and glow (the same as the left-hand wheel's first opening); is it felt? Claude alone,
  already: ME2's Save 4 on the fake headset (Jacob's Pull cast at a drone the lent marker showed); ME1's UNC20 save had no
  trained squad power; ME3 not run.
- [ ] 2026-12-03 **The squad's weapons on that wheel, and its omni-tool watch** (docs/systems/powers.md "The squadmates' weapons
  on the same wheel"), every game. Open the squad's wheel: (1) each squadmate's weapons in a band beyond their powers: roomy
  enough, and different enough from the powers? Is the one they hold (orange edge and bar) clear? (2) Reach out to a weapon:
  does it light without passing a power on the way? The right stick: part way lights a power, pushed to the rim and held a
  quarter second lights the weapon beyond it; does the depth feel right, and does a quick flick still land on a power? (3) A on a weapon: does the squadmate
  switch (ME1 with Shepard's gun out and away; ME2; ME3), the game run again, the wheel close? A on the one in hand: a red flash.
  (4) The watch, now the omni-tool's orange lit on the armour of Shepard's right wrist (as the left arm's skin, no overlay): does
  it read as an omni-tool wrist watch on the armour, power up round the arm as the wheel opens, flash at a pick, and does the
  wheel's light read as leaving its emitter as the hand moves? Claude alone (2026-12-03, ME2 fake headset): the wheel opened by
  the right stick click at the right hand, picked by the stick into the weapons' band; the overlay watch replaced the same day.
- [ ] 2026-12-04 **The squad's wheel leans back, and a stick-picked weapon stays lit** (docs/systems/powers.md; the owner's two
  notes of the same day). (1) Open it with the gun up: does it now lean back like the left hand's wheel (at least 45 degrees,
  `mevr squadpowers tilt <deg>` tries another from the next opening), and does sweeping the right hand left and right over it
  feel natural? (2) Push the right stick to the rim toward a weapon, hold, let go: does the weapon stay lit, and A switch to
  it? Once the stick is back in the centre, does pushing it part way pick powers again? Claude alone: the rules' unit tests only.
- [ ] 2026-12-02 **ME2: individual cooldowns** (docs/systems/powers.md "Individual cooldowns on ME2 and ME3", research/107; on by
  default, `[PowerWheel] individualCooldowns`): in a fight with a biotic or tech class, cast one power and at once another: does
  the second cast, each recharging on its own (the wheel's tiles, the wrist's ring per gesture)? Does combat feel too generous
  now (balance, research/107 risk 2)? Does any of the game's own HUD look wrong (an empty power meter)? Squadmates still share
  theirs. Claude alone, already: Save 4's Adept on the fake headset (Shockwave cooling 6 s, Singularity cast at once with its own
  4.5 s, the manager's shared timer 0; `mevr cooldowns off` gave vanilla back).
- [ ] 2026-12-02 **ME3: individual cooldowns** (the same): Warp then Throw at once, combos chained at once (prime with Pull,
  detonate with Throw), Tech Armor or Barrier (does its cooldown start when it explodes or ends, alone?), Cloak broken by another
  cast as before, Adrenaline Rush locking only itself; the HUD's line above the health arc. Claude alone, already: the Firebase
  Dagger fight's Adept and Sentinel on the fake headset (Warp 10 s, Throw cast at once with its own 5 s, the grenade untouched;
  `off` vanilla); Tech Armor never applied by the console's chest gesture there (research/107 section 7.3), so not checked.

### Melee by gesture (session: Biotic/tech attack targeting system)
- [ ] With your weapon away, make a fist with your right hand (squeeze the grip and the trigger) and punch an enemy:
  Shepard's pistol whip plays and hurts it. An open hand does nothing. (research/20 "Gesture only")
- [ ] B no longer melees on foot (it still backs out of menus). Flailing gives at most one strike per second or so.
- [ ] Strike enemies to your side as well as ahead; aiming and reloading must never strike by themselves. Say whether
  the 2 m reach feels right. (research/20 section 4)

### Mako controls and cockpit (session: Asset Modeling)
- [ ] 2026-12-21 hands off the controls in the cockpit (docs/systems/mako.md): sit down and push the left thumbstick: the Mako
  doesn't move; the right trigger and a squeeze off the stick fire nothing; with the right hand off the stick no reticle or
  aiming screen, the turret holding; grab the stick and both come back at once. Also with `[Mako] controls = 0`.
- [ ] From the seat, grab the lever and the stick: your hands sit on the handles with no jerk at the grab. Say whether
  the controls should be closer (straight arms). (research/47 "The hands on the handles")
- [ ] Drive: no steering surge; the lever springs back to neutral; tilt steers, twist adds to it, twist at a standstill
  spins on the spot. (research/47 "Tilt and twist split", research/46 section 7)
- [ ] Buttons: lever held, X jumps (and rights the Mako), Y boosts; the left trigger off the lever no longer boosts.
  Stick held: trigger = machine gun, A = cannon, thumbstick = turret. (research/46 section 7.6)
- [ ] Jump jets: tilting the stick during a burst pitches and rolls the Mako as wanted (20 / 15 degrees); with the stick
  let go it stays level. (research/47 "Flying on the jets")
- [ ] Nothing keeps driving after our menu, the pause menu, calibration, a recenter or a controller lost for 0.5 s; the
  next grab starts clean. Haptics: the notch tick, the full-lock buzz, the engine rumble. (research/46 sections 7.8-9)
- [ ] Riding over rough ground: comfort with the full pitch and roll, terrain poking into the cabin, the cabin's scale,
  the side screens readable. (research/47 "Riding in the Mako", research/48 section 5)
- [ ] Hazard lights in a real fight at low hull: is the red flash comfortable? (research/47 "Hazard lights")
- [ ] Take the turret from the gunner with the thumbstick, and by aiming with your free right hand; it goes back after
  3 s. While you press the repair button or hold the extraction handle (or your right hand is at the handle) the gunner
  keeps it, even with a finger on the trigger. (research/47 "The gunner"; research/48 section 27, built 2026-11-05)
- [ ] Repair button on the right desk shelf: does it sit right (squared to the shelf, along its front edge), and can you
  reach it leaning forward and down (1.14 m from the shoulder)? The ring shows the hull: green, amber at half, red low.
  (research/48 section 27 "Where", built 2026-11-05)
- [ ] Repair button: press it with a fingertip from the front, hold 2 s while the squares fill blue, the repair runs.
  With no omni-gel the squares are solid red; right after a repair (cooling down) they flash red every 1.2 s; neither
  repairs. (research/48 section 27, red built 2026-11-05)
- [ ] Cockpit joystick: twist it about its axis while holding it: the grip model turns with your hand (up to the 42-degree
  lock), on top of its tilt, and springs back straight when let go. Does it turn the same way as your hand? (research/47 "The
  stick tilts", the model's twist built 2026-11-05)
- [ ] Repair on the throttle: holding the throttle lever, click the left thumbstick: the repair runs at once, a strong
  pulse in the left hand. With no omni-gel or cooling down, two buzzes and the shelf's squares red; a click begun off the
  lever does nothing. Is the click easy to find while driving, and never pressed by accident? (research/48 section 27 "The
  repair on the throttle", built 2026-11-05)
- [ ] Extraction handle overhead: grab it with a new squeeze (never fires the cannon or boosts), pull it down about 5 cm
  (as its arrows point; pushing up does nothing since 2026-11-05: the model swings 10 degrees down, the bar about 1 cm), hold
  at the end: the "Return to Normandy?" box shows at the windshield with the cockpit still around you, and takes a
  click, a touch, A and B. Say whether the handle swings the right way and its label reads from the seat. Shepard's hand
  closes on the bar and follows its swing; pressing the button, Shepard's index points. (research/48 section 27, hands built
  2026-11-05)
- [ ] The ceiling lamps' glow spills a haze over the windshield's top (kept for now as the cabin's light on the glass):
  keep it, or leave the lamps right above the windshield (the spine's drop panel) unlit? (research/48 section 26)
- [ ] Frame rate on the PS VR2 while driving with the cockpit up (more pixels than the fake headset). (research/47
  "The cockpit's cost")
- [ ] Head aim in the cockpit (built 2026-11-18): the turret, the shots and the reticle follow where you look while both
  hands drive; does it feel right in a fight, and is the centred reticle comfortable? (research/47 "Head aim and the
  auto-turret switch")
- [ ] The auto-turret switch on the stick's base (the toggle nearest you): flip it with a fingertip (either hand): the lever
  tips away from you, a click in that hand, its glow turns from orange to blue and the gunner takes the turret; flip it back
  and your head aims again. Is it easy to find and flip without looking long, never flipped by accident while gripping the
  stick, and does the lever swing the right way? (research/47 "Head aim and the auto-turret switch")

### Game screens in the room (session: VR mod for Mass Effect Legendary Edition)
- [ ] At a vendor: click the shop's buttons with the pointer and by touch (the test rig never got a click through).
  (research/53 section 4)
- [ ] Loot bodies and containers, open an encrypted crate (the bypass on your left wrist), play the minigames in a
  mission. (research/53 sections 3, 5.1)
- [ ] The wrist projector: placement above the omni-tool's display, the fan of light, the unfold. Tap it with your right
  index: tune `[Pointer] touchTipM` until the press matches your fingertip; the hover and press ticks.
  (research/53 sections 6.1-6.2)
- [ ] Play the bypass puzzle with the d-pad to the right of it: can you reach and hold its arms with your right index while the
  left wrist holds the screen up, does sliding between arms feel right, is 0.17 m (`[OmniTool] padSizeM`) the right size, and
  do In/Out and the arrows read as the puzzle's moves? (research/53 section 6.3, built 2026-11-05)
- [ ] Screens not yet seen in the room: Options, Save, Load, Specialization, Achievements, Additional content, Game
  over; tutorial pop-ups. (research/53 section 3)

### Galaxy map, conversations (session: VR mod for Mass Effect Legendary Edition)
- [ ] 2026-12-01 ME2, Jacob's meeting on Lazarus after the mechs, first person, starting a few metres from Jacob (session: First
  person dialogue fine-tuning; research/le2-conversations-in-world.md section 24): as Shepard crouches, one fade to black puts you
  crouched behind the cover beside Jacob, at a natural crouched height, facing as Shepard faces; no crouch where you stood.
  Within a step and a half of the spot nothing changes. A/B: `mevr convo seatmark off`.
- [ ] 2026-12-03 The squad's step-up, an option off by default (session: First person dialogue fine-tuning; docs/systems/
  conversations-world.md "The squad's step-up"; research/110 section 13.5): ME2, Tali's re-introduction on Haestrom (the audit
  set's entry), `[Cinematics] worldSquadStepUp = 1` or `mevr convo squad stepup on`. The scene keeps its authored line-up; does a
  squadmate who was behind you walk up beside you (to your left or right, a little back) once the opening has settled, and does
  that read as natural or as the squad being moved? ME1: `mevr convo stepup on` in any scene whose arranged group we keep. Its
  default needs your yes.
- [ ] 2026-12-06 ME2, Miranda's first meeting on Lazarus (the shuttle bay's door), first person (session: the first-person block;
  docs/systems/conversations-world.md "The director's placement is kept"): Wilson is at the door from the start and stays there
  (no teleport, no walk up), Jacob with you as before, and Miranda's shot hits Wilson where he stands (he falls there). Seen on
  the fake headset in the scene check (2 plays and the baseline's); is the scene's composition right from where you stand, and is Wilson's door place close enough to the door?
- [ ] 2026-12-10 ME2, Veetor at Freedom's Progress and walking in scenes (session: First person dialogue fine-tuning; docs/systems/
  conversations-world.md "On the sequels the legs walk as ME1's"): you reach the building with everyone (no line on the ground), the
  Collector footage plays on Veetor's monitor in the room, Tali stands with the group after it and her lines stay first person;
  in any conversation, do Shepard's legs walk with the stick and stand again when you stop, without jitter? Needs a host redeploy.
- [ ] 2026-12-06 ME2/ME3, far squadmates walk in while talking (off by default: `mevr convo squad talkwalk on`; docs/systems/
  conversations-world.md "Far squadmates walk in while talking"): Jacob's intro on Lazarus from far away; does he walking toward
  you while his lines play read as natural (no hand gestures during the walk: the game's tree can't), is 1.8 m the right place to
  stop, and does a squadmate put behind you out of sight then walking up beside you ever feel like a pop? Its default needs your yes.
- [ ] 2026-12-03 ME2, Jacob on Lazarus, first person (session: First person dialogue fine-tuning; research/le2-conversations-
  in-world.md section 20.1a): does Jacob keep the light he had on foot all through the talk, no cyan cast and no bright rim that
  jumps at each new line? A/B: `[Cinematics] worldLighting = 1` (the director's). Claude checks a snapshot pair across a cut first.
  ME1 (Liara on Eden Prime) is only measured so far: the log's `convo: Liara's light:` lines say what changes there.
- [ ] 2026-12-03 ME2, Lazarus's shuttle after Miranda's talk and its movie, first person (session: First person dialogue
  fine-tuning; docs/systems/conversations-world.md "The screen to the world after a movie"): the conversation starts on the 3D
  screen and about 2 s in goes into the shuttle under one fade, you in Shepard's seat facing Miranda and Jacob. Is 2 s on the
  screen too long, is your seated height right, and is there only the one fade? Seen on the fake headset 2026-12-03.
- [ ] 2026-12-02 ME1, Ashley's (or Liara's, Kaidan's) squad chat on the Normandy, first person (session: First person dialogue
  fine-tuning; docs/systems/conversations-world.md "First person until the acted-on line"): the chat is first person; a romance
  line where she touches Shepard fades once to the 3D screen, and the rest stays there with Shepard and her together on their
  marks (not hugging the air). To reach the romance lines: tools/plot-beats/README.md (the culmination beats on John00, 11509f2a). Also ME2: Wilson's second conversation after First Aid on Lazarus is first person (60ea9f0c).
- [ ] 2026-11-30 ME1's continuity and the walking rule (lane ME1CONT; research/69 item 49, docs/systems/conversations-world.md
  "Continuity and the walking rule on ME1"): John02 slot 83 (Anoleis on Noveria) and 86 (Benezia), `conversations = world`. Does
  anyone still snap at a line's start or a cut (watch the one speaking and anyone beside them)? Does a line that used to start
  someone a metre off now look like a shuffle in place, and does a blend at a line's start look slow? Do the turns read as turns, and
  do the out-of-sight changes ever catch the eye at the edge of the view? Walk with the left stick: along a wall, into a closed door,
  toward a ledge and through the group: it should stop at each, never at an invisible edge where nothing is, and not walk while the
  screen is black. `mevr convo continuity off` and `mevr convo walkrule old` are ME1 as it was, for comparison.
- [ ] 2026-11-20 People leaving a first-person conversation (lane EXIT; research/conversation-exits.md): John02 slot 80, the
  council hearing played to its end in first person (`conversations = world`; `worldExit` is walk by default). After the
  conversation with Anderson and Udina, Udina should turn and walk off across the chamber and be gone once out of your view,
  not vanish beside Anderson; looking at him the whole time, he goes after a few seconds under a short fade. Also Anderson
  after his final chat, right after. Does the walk look like his own (no slide), does the fade feel justified, and is anyone the next scene
  needs ever missing? `mevr convo exit off` is the old pop, for comparison.
- [ ] 2026-11-20 People leaving a first-person conversation on ME2 and ME3 (lanes EXIT2, EXIT3; research/conversation-exits.md sections 9-12):
  ME2, Tali's reintroduction on Freedom's Progress in first person: at the conversation's end Tali and Prazza should walk off
  through the room (lane EXIT3: the game's own path, about 2 m/s) and be gone once behind the partition, no fade; the two guards
  still vanish (question 1). Is it a walk or a run, does it look like their own? ME3, the Citadel's embassies: Javik's moment with
  the hanar (From Ashes): looking at the hanar and the two bystanders as it ends, they stay about 3 s and go under a short fade
  (they can't walk); Javik goes as the game has him go. Does the wait read badly (question 8)? Is anyone missing later?
- [ ] 2026-11-17 ME3's map on the CIC's projector (lane GX3; docs/galaxy-projector-handoff.md "travel, the opening and closing"):
  from the Normandy's CIC console, A: the camera's flight into the map should not show (the CIC stays, 2.5 s), then the map on
  the projector with no blue band over the pit. Fly to the Pax system's Mass Relay, travel to another cluster: the relay's movie
  flat, with no disc or labels beside it, then the new system on the projector at once. Recenter with the map open (Back
  twice): the disc should stay on the projector. Is the map readable from the console, and is the stick's flight comfortable?
  X back to the room.
- [ ] The hitches at the conversation director's cuts (research/69 item 24, "Frame timing at the director's cuts"): play the
  council hearing in first person (`conversations = world`) with a frame capture running (menu: Advanced > Diagnostics >
  Measure frame timing, or `tools/perf-probe.ps1 -Seconds 110` as it begins), turning the head now and then. The fake headset
  shows no stall at any cut with `worldCamera` 0 or 1; this capture says whether the headset's do and whether GPU, render
  thread or game thread (2026-11-13, VR performance session).
- [ ] 2026-11-08 landing squad screen (codex/galaxy-one-display, research/53 section 7): Land on an uncharted Mako planet
  after map travel; PartySelect must be readable and clickable in the room, with no remaining cinema screen, old Normandy
  viewpoint or floor clipping. Pick two squadmates and confirm; check the Mako view and extraction/return to Normandy.
  Repeat a normal airlock PartySelect and a shop/omni-tool screen. Log should discard the saved view on player/world change;
  landing before an on-foot camera should say `uses the destination's current camera` and show no held-view swap.
- [ ] 2026-11-08 table return (codex/galaxy-one-display, research/51 8.4): from the CIC, select galaxy -> cluster -> system ->
  planet, use Survey / Return and open/cancel/confirm Travel with ray and fingertip. All map pages and buttons stay at the
  projector; no Halcyon galaxy flat panel, including warm-up. Travel through the movie and any arrival radio conversation;
  the return must align with the same console, not float tens of metres away. Back out each level, close/reopen twice,
  then reopen directly at system/planet. Check both eyes and labels; expect one capture pause per interruption, a
  `returning to the CIC table` line and one window restart, no repeated start/pause loop. Not run in game for this patch.
- [ ] At the CIC projector: pick a cluster, a system, a planet, then Travel. Does the travel box take your click? (The
  test rig ignored it.) This is also the first headset check of clicks on any flat menu. (research/51 section 8)
- [ ] From the console: are the map's labels readable, and does the disc's near edge draw over the console? (research/51
  section 8.1)
- [ ] The 3D screen without crossed eyes (2026-11-12, research/52 "Cross-eyed"; players reported it): the dialogue wheel,
  subtitles and the title's menus now stand 0.5 m in front of the screen (`[Cinematics] uiLayer`, `uiForwardM`, live), and
  over-the-shoulder shots no longer come out of it (`convergeM` 0.8). Read the wheel over Shepard's shoulder (Avina on the
  Citadel): it should look in front of the shoulder, with no doubling. Faces should still look round, not cardboard (if flat:
  `convergeM = 1.0`). Pick a reply with the pointer on the title's menus: the dot should land on the button you aim at.
- [ ] A conversation and a cutscene on the 3D screen at the new defaults (2.9 m wide at 3.5 m, depth 1.0%, 16:9, the
  headset's full rate; research/52 "In the headset"): no cross-eyed strain (also at a conversation's first second), subtitles
  inside the 16:9 frame (if cut: `[Cinematics] aspect = 0`, live), camera pans smooth at 90 (if they stutter: `fullRate = 0`,
  live), the dialogue wheel readable, the pointer picks a line. The 1.5% / 3 m at 2.6 m first default was "a little
  cross-eyed" (2026-11-06). The screen stays put when you lean or look away mid-scene. The floor and horizon around it give a
  sense of place without competing with it (too bright or too dark: `[Cinematics] backdropBrightness`, live; off: `backdrop = 0`).
  Entering and leaving a cutscene or conversation: a short dip from black instead of a hard cut, smooth, not too long or too
  short (`[Cinematics] fadeS`, 0.35 s, live; 0 off).
- [ ] **People walk to their marks** (2026-11-11, research/69 "People walking to their marks"; `[Cinematics] worldWalk = 1`, the
  default with First person): in the medical bay scene on the Normandy (Anderson, Ashley), when the scene moves someone to
  another place they turn and walk there with their own walk, not a slide or a jump, and stop on it; seen on the fake headset
  (Anderson mid-stride, then standing on his mark; the ankles alternate 30-70 units apart at 130 u/s). Watch for: gestures
  coming back on their next line, a walker turning to face the scene once there, anyone walking through a bed or a person,
  and anyone who stops short (they stay where they got to; the log says `the game's AI didn't move it`).
  `worldWalk = 0` off, `2` the old slide.
- [ ] **Groups composed** (2026-11-11, research/69 "The composition of groups"): when a scene opens with a cut and someone
  is brought into view, they stand turned in toward the group (not square to you); a squadmate who isn't in the
  conversation stands beside you, about 1 m to the side; in a scene that opens without a cut, someone out of view within
  8 m walks into the group instead of appearing. Watch for anyone placed inside furniture or facing away from the speaker.
  Since 2026-11-11 those brought into view take the seats that let the people who talk to each other see each other
  (research/69 "Seats for the pairs"): in Joker's cockpit scene Kaidan, who talks with Joker, should be where he can look at
  him without twisting.
- [ ] **Walking during conversations** (built 2026-11-09; checked on the fake headset with `mevr convo walk`: 5.47 m during the
  Garrus wheel conversation, nobody snapped; the squad stays put; a 0.7 m clearance around people built after it, unchecked:
  walk straight at Garrus and you should go around him; research/59 "Walking during conversations";
  `[Cinematics] worldMove = 1` with `conversations = world`): in a wheel conversation (Garrus at C-Sec Academy), with the wheel
  down, push the left stick: you walk where you look at a walking pace, the people turn to follow you, the subtitle stays under the
  speaker's face and the wheel in front of you when it opens; at 3 m from the speaker you slide along an invisible circle, a wall or
  a ledge stops you; the wheel takes the stick while it's up. Watch for your body or arms left behind, a snap back onto the mark at
  a camera cut (the log's `kept in place` for Shepard), or the squad standing where they were. `worldMoveLeashM`, `worldMoveSpeedMS`
  live; `worldMove = 0` off.
- [ ] **The fade to black moves you** (2026-11-16, research/69 item 41; Claude can check the council walk on the fake headset
  first): in first-person conversations and scripted walks, whenever the game fades to black and moves Shepard (into an elevator,
  across a room), you come out of the fade where he is, never left behind; the walk with Anderson to the Council still walks.
  Log `convo: at N s under the game's black screen the player goes with Shepard`, `moment: ... under the game's fade to black`.
  `[Cinematics] worldBlackMoves = 0` is the old rule; `worldCuratedWalks` adds walks that keep walking.
  The lift up from Liara's cell on Therum (research/69 item 42): you ride up with it, the conversation's view never stays at the
  bottom, and you can walk on the lift (log `convo: ... the player rides with it`).
  The dancer's seat at Chora's Den (research/69 item 43): first person now, not the 3D screen; you sink into the seat with
  Shepard, facing the dancer, the stick doesn't walk, you come back up when he stands (logs `convo: ... Shepard sits down`,
  `... gets up`). Comfort of the sink and the seated eye height.
- [ ] **First person for every conversation: the robustness round** (built 2026-11-09, research/69 "To check in the game"; Claude
  checks these on the fake headset first, when the game folder is free). Checked there 2026-11-09: placements withheld at their
  source (the wake-up scene: 28 withheld, 0 undone), the walk stopping at a trigger's edge, and another scene's start held during
  a flowed scene and fired again after it (Chorban over the Garrus argument). Still for the fake headset: `worldAutoScreen = log`
  naming the scenes with no place for the player. Then in the headset: a staged conversation
  (the medical bay, Anderson on the Normandy) with nobody shifting at the cuts, and people still turning to face the speaker.
- [ ] **First person from the menu** (2026-11-10: Comfort > Conversations > First person (preview); the owner's call whether
  the button stays): choose it in a level, talk to someone, switch back to 3D screen: each change applies to the next
  conversation, nothing stays held. Then the sample in research/69 "The headset sample", one scene of each kind.
- [ ] **The validation saves** (2026-11-10: John02 slots 80 to 89, table in scratch/validation-saves.md; written, not yet loaded
  once): does each load, do you stand a few metres before the scene with nothing started, and does the scene start when you
  use the person or walk in? Note the slots that do not start (their plot may want more than the generator set).
- [ ] **The council from slot 80** (research/69 "The view walks"): use Anderson. He turns and walks up the first flight; a short
  dip as the script switches him off; the hearing begins with no dip while you stand at the stairs; walk up, or leave the
  stick and be walked the 21 m to the podium, where your body is under you again. Look for: your own body visible anywhere
  on the way, the flash of the cinema screen as his walk begins, how the dip reads, and whether arriving next to Udina with
  Anderson already there is acceptable until he walks the rest himself.
- [ ] **Voices from where people stand** (research/69 "The voices, placed", 2026-11-10; measured from the PC's output,
  never heard): slot 81 at the podium with headphones: Anderson beside you should sound to your right and stay there
  in the room as you turn your head; the Council should sound as before (in the middle, an intercom). Slots 87 and 89:
  the speaker in front. Walk away from someone speaking: a little quieter by 4 m. Look for: a voice that jumps between
  ears on small head turns (the pan is plain left/right, no HRTF), the step at 8 m, a voice too quiet at a distance
  (`worldVoiceFalloffDb = 0`), and whether the far voices want an intercom's colour (none yet). `worldVoices = game` is
  the game's own mix.
- [ ] **The game's audio for two ears (OpenAL Soft)** (research/69 "OpenAL Soft as the mod ships it", 2026-11-10; in the
  deployed build, measured only): with headphones, on foot and in fights, do sounds come from where they are, including
  behind you; does anything sound wrong or missing; is the level the same as before (`[Audio] gainDb`, 3, makes up the
  3 dB OpenAL Soft's mix was under the game's)? A
  conversation: a voice beside you is beside you. `[Audio] spatial = game` in `ASI\LE1MEVR.ini` (next start) is the game's
  own audio to compare; `soft` is OpenAL Soft without the head filters (for loudspeakers).
- [ ] **People talking near you, and your own gun** (research/69 "The audio list", 2026-11-11; built offline, not yet run in
  the game: Claude checks items 6 to 9 of research/69's "To check in the game" on the fake headset first). With headphones,
  on foot: people talking within a few steps (the Garrus argument at C-Sec with first-person conversations on, a squadmate's
  banter, people chatting in the Wards) should sound from where they stand and stay there as you turn, not inside your head;
  walking away they get a little quieter, past 8-10 m they go back to the game's mix. Your gun's shots: from the gun in your
  hand, not from between your ears (if they still sound centred, the shot belongs to Shepard's pawn: say so). Listen for: a
  voice that starts in the middle and jumps to its place, someone placed who isn't talking (their other sounds should not
  move), a crowd where the speaker isn't placed. The menu's Sound page: Headphones 3D / Speakers / The game's own and Loudness
  (both from the next start), People around you and Your gun (at once).
- [ ] **Who looks at whom, and nobody pivots** (research/69 "Who attends to whom", 2026-11-10; run in the ceremony on the
  fake headset): slot 81 at the podium. When a councillor speaks, Anderson and Udina should glance at the Council; when
  Anderson speaks to you his head and chest turn to you while his feet stay toward the Council, and Udina keeps his back
  to him; nobody's body turns. Then walk behind someone who is speaking to you (a 1:1 conversation, slot 87 or 89): past
  about 80 degrees held a second the body re-faces you, slowly, and it is a slide (no animation exists). Look for: the
  speaker's chest twist looking strained (`worldLookReach = 0` is the game's own, weaker reach), bystanders' glances that
  feel like too much or too little (`worldGlanceDeg`), a slide that bothers you (`worldTurn = off`: no body ever turns).
  Since 2026-11-11 nobody re-faces you while you stand where the scene put Shepard, and nobody seated ever does (Joker
  turned in his pilot's chair: research/69 "Virmire and the cockpit"): walk off the mark to see a re-face at all.
- [ ] **The ceremony again, slot 81** (the three fixes of research/69 "The ceremony in the headset"; not yet run in the game):
  your own body and arms stay while the council speaks; picking a reply with the stick no longer moves you; no blink at the
  end of the walk along the pathway (the blink as the walk begins is still there: known). And slot 80, the hearing: the
  dip as Anderson is switched off on the stairs should still come.
- [ ] **Scripted walks met in play** (2026-11-11, research/69 "The scripted walks, named"; on the fake headset): Noveria, when
  the whole squad goes down and the script brings you round: the world stays (no cinema screen for a moment while the screen is
  black); the double homicide in Port Hanshan after talking to Anoleis: one dip to the crime scene and you face it (not a wall);
  Feros's first creeper on foot: you walk after Shepard, no cut. Look for a flash of the screen at a scene's start, and where
  you face after any dip.
- [ ] **The hearing after walking with Anderson** (2026-11-13, research/69 "The body that stayed at the mark"; fake headset
  with replayed hands: the body within 0.11 m of the eyes, from 3.85 m): slot 80, use Anderson and walk with the stick while he
  walks up, and keep pushing through the fade. At the podium your body should be under you, and stay under you through the
  hearing and the two conversations with Anderson after it; the stick should not walk you until you let go of it once. Look
  down and at your hands. The log should have no `arm IK: body anchor: third person` during the scenes, and the summaries
  `"thirdPersonS": 0.0`. While you climb the stairs behind Anderson, Udina should stand at the podium and the three
  councillors on their balcony (research/69 "The council during the walk"; Saren appears with the hearing); say whether the
  chamber still looks empty or anyone pops in.
- [ ] **Kirrahe's speech, slot 88 again** (2026-11-11, research/69 "Kirrahe's camp"; the save fixed, not yet loaded): use Kirrahe:
  the planning conversation should play first (Kirrahe on the stage, not missing from his shots), then the speech to his troops
  with its music, and the screen should not stay black afterwards. Still on the 3D screen until item 20 is run in the world.
- [ ] **Long dialogue choices** (2026-11-11, research/69 item 23; built, not yet run in the game): a wheel with long replies
  (the hearing's "The Council won't help us.") shows each reply whole on the wheel, the same text size as before, and no stray
  letters elsewhere in view.
- [ ] **The council hearing at your own height, every moment** (2026-11-30, research/69 item 50, lane HEIGHT1; the rule: a held
  view's height is the floor lock's on foot, every frame; fake headset: measured at 1.869 m and 2.05 m, the old rule against it):
  John02 slot 80, walk with Anderson and the ride up, then the hearing, then the talk with Anderson and Udina after its fade:
  your eyes stay exactly as high over the floor as on foot the whole way, with no jump up at the hearing's start, at a cut to
  Shepard's place or after the fade, and nothing that slowly sinks or rises; crouch for a second anywhere and the view goes down
  with you and comes back up. When the screen goes black you are with Anderson and Udina (a short fade), and you can walk with
  them or stay. Then sit at the dancer's seat in Chora's Den: the seat still sets your view. The log afterwards (`tools/mevr-log.ps1
  -Game LE1 -Tag 'floor lock: (a held|held|the held)'`): every `the held view ended ... largest error` within 0.02 m, no `the eyes'
  height stepped` lines but the seat's and the cuts' under a dip.
- [ ] **Virmire's briefing and the fade inside a scene** (2026-11-14, research/69 item 40; fake headset: the 0.66 m step walked,
  no second blink; a move past 1.5 m under a scene's own fade not seen in the game yet): Kirrahe's briefing at the camp: when the
  screen goes black and people move, you end up beside Shepard's new place (a short step walked, a longer one under one dip), with
  no 3D-screen flash, even when the game hitches. Say if any black screen inside a conversation leaves you behind.
- [ ] **Conversations where you start them** (2026-11-12, research/69 item 28 "The conversational circle", second design; run on
  the fake headset): any conversation (slots 83, 85, 87, 89): you stay where you started it, the person you talk to stays where
  they are, nothing walks you. Someone who takes part later walks over a few lines before speaking; Avina (the hologram) and anyone
  seated never move. Walk around: slower than on foot, at most about 4 m from where you started, not while the wheel is up. Turn
  with the right stick (your comfort setting: snap or smooth; never tried with controllers). Nods and gestures as the game has them.
  Staged: the Council's hearing (slot 80) and Kirrahe's camp (slot 88, now in first person) open with a short fade to the scene's
  own places and nobody turns toward you. Also: the staged list in research/69 "The staged scenes" (which scenes should be staged).
  Your squad (2026-11-12, research/69 "The squad's formation, held"; fake headset): start a conversation with squadmates near you
  (your own career's saves: any NPC on the Citadel): they stay with you, stroll a step or two to your left and right, a little
  behind, and face whoever you talk to; no squadmate says "on it" or similar; after the conversation they follow you again.
  Heads (2026-11-12, research/69 "Heads that look past the player"; fake headset): in Girard's scene (Presidium, a squad save in
  `%LOCALAPPDATA%\MEVR\squad-saves`, slot 80) Girard looks at your eyes, not at an empty spot beside him.
  Virmire's start (2026-11-12, research/69 "Virmire's start from above"; `%LOCALAPPDATA%\MEVR\squad-saves\John02_70.pcsav`, Kirrahe
  in front of you): after the planning the screen goes black; when it clears Kaidan and Ashley stand beside you and Kirrahe walks
  out to his troops behind you; you are walked half a metre as if by your stick (push yours to take over); turn round to watch.
  Eyes (2026-11-12, research/69 "Heads at the drawn eyes"; fake headset): in Virmire's start and at the Council's hearing,
  Kirrahe and the councillors look you in the eye, not just past you, and nothing of Shepard's own body is in front of your
  face; turn with the right stick during any conversation: you turn on the spot, not round a point in front of you.
  Walking along (2026-11-12, research/69 "Walking along"; fake headset pending): in Anderson's walk to the Council (John02 slot
  80), stand still: once he is 3 m ahead the walk stops and waits; walk up to him and it goes on. Walk along with him: it never
  stops.
- [ ] **The view beside walls** (2026-11-11, research/69 "The camera that fell to Shepard's knees"; fake headset): on foot,
  walk face-first into a wall, stand right in front of a pillar, let a squadmate cross close in front: the view stays at
  your eyes, never drops to Shepard's knees. `[Game] cameraCollision = 1` brings the game's camera collision back to compare.
- [ ] **Hackett's call at the galaxy map** (2026-11-11, research/69 "Hackett's call and the surveyor, run again"; fake headset):
  use the CIC's console with a transmission pending (after a mission): Joker's line and Hackett's call play where you stand,
  no cut; when the map opens after it, no flash of the flat screen and no double blink.
- [ ] **First person after many loads** (2026-11-11, research/69 "The coverage pass from saves"; fake headset): quickload
  20 times in a row without opening the pause menu (die and reload, or F9): the view on foot stays at your eyes, never behind
  Shepard. Halcyon's log says `[FPCAM] owned table full: N dead entries of earlier levels dropped` once you pass 16.
- [ ] **The ending's last walk, from Shepard's eyes** (2026-11-11, research/69 "The scripted walks, named", "The ending's other
  branch"; fake headset): after the Council's conversation on the 3D screen, one dip into the tower and about 15 s in first
  person before the ending's movie. In the snapshots the platform under you is pure black up to an edge 2 m ahead (the
  cutscene's cameras never look at it; not the near plane, not culling). Say whether it reads as a dark floor or as a hole
  you stand over: a hole sends this walk to the 3D screen. Both branches (paragon over renegade or not) behave the same.
- [ ] **Walking follows the stick** (research/38 "Linear walking" and "The start step and the speed from the push",
  2026-11-13; fake headset measured): on foot, push and let go of the left stick: you should move at once (no start delay), stop
  at once (no coasting), and your speed should follow the push (half a push a walk, a full push the run). Say how the legs look
  when you look down at in-between speeds, and whether a full push in every direction reaches the run (`[Hands] linearFullAt`
  0.9 lowers it). For comparison: `[Hands] startStopAnims = 1` (the game's start and stop steps), `linearStick = 0` (the game's
  walk/run jump at 70%), `linearWalk = 0` (the game's ramp). In a conversation the walk is 1.4 m/s again: say if that's too fast.
- [ ] **A scripted walk, standing still and walking along** (built and run on the fake headset 2026-11-10, research/69 "The
  script's Shepard, the player's view"; walking along since 2026-11-12, "Walking along"): slots 80 and 81. Stand still after
  using Anderson: no flash as the walk begins; nobody walks you any more: once Anderson is 3 m ahead the walk waits. Walk along
  instead: no blink on the walkway, and no wall a few metres in (fixed 2026-11-12). Look for: how it feels to have no body
  while your view is away from Shepard's (the cost of this design), how often the walk waits for you at full stick (three
  times in the Spectre's walk on the fake headset: the walk is faster than the stick), the blur gone from people during it.
- [ ] **No flash as a conversation begins** (the same note): any ordinary conversation from on foot (slots 85, 87, 89):
  until 2026-11-10 the 3D screen showed for an eighth of a second at every start.
- [ ] **The legs in a scripted walk and the walkway's blink** (research/69 "The legs under the player, the walkway's
  blink", 2026-11-10): slot 81. Stand still after using Anderson and lean forward to see your legs: they should stand
  (not walk in place); once you are walked or walk yourself they walk. Walk along with the stick: no blink on the walkway
  as the Council appears ahead (it pops in); is that better than the blink? (`worldDipWithinM = -1` is the old blink.)
- [ ] **Your own body in a conversation and a scripted walk** (research/69 "The first shot" and "The body that stayed
  culled", 2026-11-10; fixed on the fake headset): look down at yourself during an ordinary conversation (slots 87, 89), on
  the walk to the Council and at the podium (slot 81), from several head angles and standing off your room's centre: arms,
  hands and chest should be there throughout, the floor under you and Udina beside you too. Also on foot: glance down
  about 45 degrees with your arms at your sides, then raise your hands. Look for: the legs walking in place under you
  during the scripted walk (not fixed yet).
- [ ] **A walk-in you don't walk** (built 2026-11-10, research/69 "The guided walk-in"; on the fake headset Virmire's first
  conversation walked the player 5.3 m toward a 7.1 m mark; `[Cinematics] worldWalkInS = 5`, -1 never): start a conversation
  from a few metres away and leave the stick alone: after five seconds you should be walked to Shepard's place at walking
  pace, around people, and stop when you touch the stick. Is five seconds right, is being walked comfortable (no vignette
  yet), and does it read as the game leading you or as losing control?
- [ ] **Becoming a Spectre in first person** (ran on the fake headset 2026-11-10 with nobody at the stick, fired past its plot
  check: held 22.7 s, the track withheld, the script's teleport 9.8 m up the stairs taken as the same space): you should walk
  up to the council yourself, or be carried there after 12 s. Look for black flashes and for where the council's
  conversation finds you.
- [ ] **An NPC who walks during a conversation** (Lieutenant Durand on Chohe; research/69 "The morning round"): her walk
  should play as authored and end without a flicker (the walk's last step is accepted, not fought).
- [ ] **A conversation that opens without a cut** (built 2026-11-09, research/69 "The opening without a cut"; on the fake
  headset three Noveria conversations opened with no dip and the view where it was; `[Cinematics] worldOpening = auto` with
  `conversations = world`): walk up to someone and talk: no dip from black, you stay exactly where you stood, the person turns to
  you; Shepard's body should be under you, not a step away on his mark. Then one whose mark is across the room: still no dip, you
  walk over while they talk, the wheel waits. A dip should come only when the scene is somewhere else (after a cutscene,
  another room). Watch for people popping onto their marks in front of you at the start.
- [ ] **The walk to the council with Anderson** (built 2026-11-10, research/69 "A moment in the world"; ran on the fake headset
  with nobody at the stick: the view held, the teleport withheld, the hearing opened as a walk-in 21 m from the podium;
  all defaults of the first-person mode since 2026-11-10: only `conversations = world` is needed): in the Citadel Tower use Anderson at the stairs: he says
  his line and walks up; you walk with him in first person (no 3D screen, no black). **Since 2026-11-10 the hearing itself
  opens with a dip to the podium** (it begins 2.3 m into your walk, and putting Shepard back under you then ended it in 9 of
  16 runs: research/69 "The hearing that ended at once"); say whether that dip is acceptable until the walk-in is rebuilt
  so that the view walks and Shepard stays where the script has him. Stand still instead: after 12 s you are carried to the top of the stairs
  (`worldMomentPatienceS`). Look for: the black screen flashing, Anderson vanishing and another one standing at the podium,
  Shepard's legs walking on the spot, and how the hearing reads from the podium (it was made for cameras 38 m away).
- [ ] **A moment on foot: Chellick's bump** (built 2026-11-11, research/69 "A moment on foot"; seen on the fake headset with a
  replayed head and hands; host and mod together): on the Citadel's lower wards, use the spot where Chellick bumps into Shepard.
  You see it from your own eyes, full frame (no black bars, no shot of Shepard from behind); Shepard's body goes with you while
  the script walks his pawn; the conversation with him opens without a cut, a step away. Look for: a frame of the matinee's
  camera as it starts or ends, where Chellick bumps (he aims at Shepard's pawn, not at you), and the guided walk's pace.
  **Benezia's entrance on Noveria** the same way (built 2026-11-11, research/69 "A moment after a conversation"): after her
  conversation the walk down the stairs is first person, not the 3D screen; look for a flash of the screen between the two and
  how the squad in her stasis reads from there.
- [ ] **Flowing conversations** (built 2026-11-09; two Noveria chains checked as barks on the fake headset, research/59 "Flowing
  conversations" > "In the game"; `[Cinematics] worldFlow = all` with `conversations = world`): in a career that hasn't seen them,
  the walk-up scenes play as barks while you keep walking (Garrus and the Executor arguing at C-Sec, Chellick's opening lines,
  Udina and Anderson's arrival lines, Joker's first line), then the wheel conversation starts as First person has it. Look for
  the log's `convo flow: ... plays as barks`, **the subtitle on the HUD panel (none showed in the fake headset's frames, and none for the game's own barks either
  there: research/69 "The subtitle of a line played as a bark"; with your subtitles on, compare a bark of the game's own, people
  talking as you pass, with a flowed scene)**; since 2026-11-11 a flowed scene's lines are subtitled on the HUD panel above the
  health arc (research/69 "Subtitles for flowed lines"): say whether they are big enough to read, no camera cut, the people standing where the level left them (the stage's
  placement is skipped), the scene ending early if you walk off beyond 25 m. `worldFlow = off` puts the game's flags back live;
  `mevr convo flow` lists them.
### The omni-tool menu on the wrist

- [ ] 2026-11-09 rail/fingertip/power follow-up (research/57 section 9): tap the wrist, then Equipment. The standalone rail
  fades in place for 0.10 s during the 0.18 s screen unfold, then slides from behind the right edge over 0.43 s (cubic in-out),
  without crossing the screen. Completion log must include distance, duration, frames (about 39 at 90 Hz) and elapsed time.
  Touch/ray during emergence selects only the visible rail. Compare drawn right fingertip with touch on rail, Inventory's
  tabs/Equip, bypass opening buttons and puzzle d-pad: source logs must say Shepard's drawn fingertip through modes 7/10,
  with no accidental wrist close or projecting-left-hand click. Switch all tabs, close/reopen via the game, compare railSide=left.
  With `mevr omnitool on` and `mevr omnitool params`, inspect first-wake emitter/LOD0/distribution/InstanceParameters/material
  discovery and cache `0 entries` vs unavailable. Judge the 0.60 s dim-to-lit gauntlet/display/fan and unchanged close.
  A `nothing found: full at once` line is fallback; a named route needs visible coverage QA. Repeat power wheel and seated/standing.
- [ ] Rail handoff and provenance (2026-11-07, research/57): test touch and ray picks with identical wrist/head poses, including
  Equipment while facing a selected useable. No large Halcyon menu quad or UI-world backdrop should appear; Equipment -> XMods
  and Computer -> Options/Save/Load stay on the wrist, without `opened by using ...`. Genuine use-opened equipment keeps its anchor.
  Repeat with an excluded `[WorldUi] screens` entry (Halcyon panel), world UI off, a rejected opening, backout/screen switches,
  a load/unload, and the Mako; verify galaxy mode 9, mode 10's puzzle/d-pad, front end, movies, conversations and cinematics.
  Arm burst snapshots before selection; inspect composed eyes and layer JSON. The heartbeat's per-Present `flat-panel frames
  during reservation` must be 0; burst snapshots alone are not every-frame evidence. Check reservation release/cancel/timeout logs.
  Release tooling needs `[Debug] requests = 1`; pose replay needs `[Pointer] setCursor = 0`. No runtime checks performed for this patch.
- [ ] Tap your left wrist with your right index: the omni-tool's rail opens beside it (Squad, Equipment, Map, Journal,
  Codex, Computer, Close), its entries readable; a tap on an entry opens that screen on the wrist. Reaching for a wrist
  screen's lower buttons must not close it. (research/57 sections 2-3 and 6, built 2026-11-04/05)
- [ ] The hands' neutral trim (squad-placement session, research/25 section 10; second rule 2026-11-06 after the first rolled the
  hands palm up): calibrate again (Body & calibration > Start calibration), arms straight with wrists straight in the T pose and
  ahead. The log's `calibration: left hand: neutral trim (...), N deg from the default hand angle; the arms-ahead and T poses'
  fingers M deg apart` (and right). Without touching the hand angle, do the empty hands sit naturally on yours? Do the pistol and
  rifle targets show (the board failed for lack of swapchains on 2026-11-06)?
- [ ] The body at your size (squad-placement session, research/58, built 2026-11-06): on foot in first person Shepard's
  body, hands and gun are scaled so his eyes are at the view (`[Body] scale = auto`; the heartbeat's `body scale:` line says
  the factor). Your `Custom 1` profile lowers the view 8.2 cm (`cameraOffsetUp = -0.082` in MELEVR.ini): try it near 0 so the
  view is at your real eye height (the factor then about 1.08). Do the hands sit on your real hands, does the rifle feel
  life-size, do the sights still line up? `mevr body scale off` compares.
- [ ] The wrist tap's target (squad-placement session; built 2026-11-05 evening after the first try found nothing to aim at):
  weapon holstered, raise the left wrist: a faint orange button on the back of Shepard's forearm, just behind the wrist?
  Touch it with Shepard's right index fingertip (the hand you see, pointing): brighter, then cyan with a light tick, and the
  tap opens the rail. Does the drawn finger reach it comfortably, is 4 cm right? The log's `omni-tool rail: a reach for the
  wrist target` lines give the closest approach of each try. (research/57 section 3)
- [ ] The tap opens the rail late in a long session too (Biotic/tech session, 2026-11-06: on 11-06 the tap fired ten times
  and the rail never showed: SteamVR refused its swapchain, XR_ERROR_LIMIT_REACHED, after the calibration, the main menu and
  the power wheel had taken theirs). Play a while (calibrate, open our menu, use the power wheel, a scope, the galaxy map),
  then tap: the rail, the sights and the targets all still show? The log's `swapchains:` lines say what was refused and what
  was freed for it (`plugin/Swapchains`, gotchas/openxr-swapchain-limit).
- [ ] On the wrist's equipment screen with your real fingertip: the weapon tabs, Shepard's and the squadmates' tabs, a list
  row, Equip, a swipe to scroll. Does each land on the first tap (the targets are 0.8-1.4 cm)? (research/57 section 6,
  built 2026-11-05)
- [ ] The squad member behind the equipment and squad screens: there, switching with the tabs, comfortable at the
  backdrop's opacity (`[WorldUi] figureOpacity`, 0 = the backdrop's 0.8)? (research/57 section 7, built 2026-11-05)
- [ ] The wrist screens' size: 0.70 m wide now (0.55 before). Set it live with our menu's Comfort > Game screens > Wrist screen
  size (0.40-1.00 m): which size reads best without turning your head, with the rail beside it? (research/57 section 2, built
  2026-11-05)

### Thespian mode (session: Low-latency voice squad commands; research/70; built 2026-11-13, off by default)

Turn it on: the menu's Voice page > Thespian mode > Speak Shepard's lines (or `[Thespian] on = 1`).

- [ ] The panel: readable at its distance, low enough that the speaker's face is clear, not in the way of the hands;
      in a first-person conversation and on the 3D screen (there it stands ahead of the head, under the horizon).
- [ ] Read a whole line: the row lights within a few words, the words light as said, the reply is taken about a
      quarter second after the last word, Shepard's recording is not heard, the other person answers at once.
- [ ] Start reading while the other person still talks: nothing is taken until their line has ended.
- [ ] Say only the label; stop half-way through a long line (taken after about a second with Performer); say
      something that is no reply ("Didn't catch that", nothing taken); cough, talk to someone in the room.
- [ ] A real microphone's quiet clock: does a noisy room (a fan, the game through speakers) keep it from ever being
      "quiet"? (`mevr thespian status` shows `quiet N ms` and the level.)
- [ ] Pick with the stick instead: the game's wheel is hidden under the panel (Thespian) until the left stick moves; then it
      comes back where it always stands and the panel folds away. Shepard's voice plays as ever (or passes silently with
      "Silent"). Does a resting thumb bring it back by accident?
- [ ] Investigate topics from the main level; a charm or intimidate you don't have is greyed and can't be said.
- [ ] Names (since 2a7768a8, research/70 section 10): read lines with Saren, Eden Prime, Benezia at the Council hearing
      (validation save John02 80); does the log's `key terms` list them and the transcript spell them? Labels that share
      a reply (the hearing's last wheel: three labels, one line) stand as one row. Mumble the one word that tells two
      similar replies apart: "Not sure which" shows, nothing is taken, and reading it again or saying the label takes it.
- [ ] The squad's radio (left grip at the ear) still works on foot after a conversation, with its own key terms.
- [ ] (2026-12-06, research/121) A reply the game refuses to queue: Thespian then ends the conversation as the game's own handler
      does (BioWorldInfo.EndCurrentConversation). On ME1 that same call, sent mid-line by the runner's test aid in Opold's scene
      (Noveria), left the camera in the conversation's (letterboxed, behind Shepard, on foot after the end) until the next level;
      Avina's same end came back in 0.24 s. A player route through Thespian, unmeasured: if the view is ever stuck behind Shepard
      after a Thespian reply, report it from the menu.

### Squad orders by gesture (session: Low-latency voice squad commands)
- [ ] Squeeze the left grip with the hand away from the gun's foregrip zone, the grenade slot and a hot receiver, and
  point with it: let go on an enemy group (attack), on the ground past 2 m (move there), near you, on a squadmate or on
  nothing (follow). Pointing at a squadmate as you squeeze gives the order to them alone; otherwise both get it. Judge
  the feel: the cones (8 degrees on an enemy, 12 on a squadmate), the haptic ticks, whether a squeeze meant as the
  support grip or a grenade ever becomes an order, and how long the AI takes to react (the game's own 1-1.5 s order
  delays). Built 2026-11-04. (research/54 "The flat orders", `[SquadOrders]`)
- [ ] Squad placement (session: VR mod for Mass Effect Legendary Edition, built 2026-11-05): hold the right B on foot, an arc
  leaves your right hand and a ring lies where it lands. With two squadmates a wheel opens at your right hand first: move the
  hand left (first squadmate), up (squad) or right (second) to pick, then aim; let go and they walk there and hold it.
  Double-tap B: everyone back to you. Drop it at your feet for a regroup (green); on a wall or out of reach it's red and
  calls off. Judge: the wheel's size and the 7 cm pick distance, whether a pick happens by accident when you start aiming,
  whether the pulses tell who without looking, the double tap's timing (0.35 s), the arc's reach (14 m/s: 20 m at 45
  degrees), and whether the arc drawn over walls (no depth test) confuses. With two squadmates, both sent to one ring: do they
  crowd? (research/54 "Placement by an arc", "The selector", "The squad wheel")
- [ ] In a fight, `mevr say "<name>, hold here"` typed by Claude while you watch: does a held squadmate stay put under
  the HOLD formation, does a hurt or crowded one visibly fall back to cover and come back when it's calm, and does being
  re-ordered every few seconds make them twitch. Claude can read the logs; only you can see whether it looks right.
  Built 2026-11-04/05. (research/54 "Standing orders", "A real hold", "Retreat to cover")
- [ ] Voice orders (built 2026-11-05, never heard a real microphone yet): hold the LEFT grip with the hand at your left ear
  (the radio), say "Garrus, take out those troopers on the bridge", let go. Judge: does the squeeze at the ear ever
  become a grenade, a support grip or a flat order (and the other way round); the haptic ticks (start, release, one for
  an order given, two short for "say again?"); whether the order lands before you've lowered your hand (the release to
  the squadmate's move or line); whether the game's own line comes after a move or attack, and whether our fallback line
  (`PlaySoundSet` 70 / 61) fits when it doesn't; names over Link / Steam Link ("Rex", "Gurus" on synthesized speech: the
  parser absorbs those; a name the rules can't place goes to the model); the ducked game audio. Set `[Voice] model`
  (tiny / small / medium) if the partials lag. (research/54 "The voice path built", `[Voice]`)
- [ ] The recognizer on one thread (2026-11-06 late, research/54 "One thread for the recognizer"; needs the host and `ASI\voice`
  redeployed together, the game closed for it): speak a few orders; does the game keep its frames while you talk (the log's
  `render levers: last 10 s: N frames` near 899 during a listen, 700 before the fix), Task Manager one busy core, not all,
  and `voice: ... the costliest N ms` under 100 for tiny? If a partial costs more than 250 ms now, `[Voice] intervalMs = 500`.
- [ ] The menu's Voice page (2026-11-06, research/54 "The menu's Voice page"; needs the host and `ASI\voice` redeployed
  together): open the menu > Voice. Is your headset's microphone listed and picked, and does the Input level bar move and say
  "Hearing you" when you speak (and stay low when you don't)? Pick another microphone: the status says Restarting, then Ready
  with the new name within a few seconds, and the bar follows the new one. Try Small, then back to Tiny.
- [ ] The ear's contact buzz (2026-11-05 evening, `[Voice] earCue`, `earCueStrength` 0.4): the open left hand hums in the
  left controller as it comes within `radioRadiusM` (0.20 m) of the ear point (8 cm left and 3 cm below the eyes), stronger
  nearer it, and stops when you squeeze (the listen's own tick) or leave. Does it find the spot without looking, and is 0.4
  felt but not annoying while the hand passes the head (reloads, the wrist tap)? (`game/Voice`, `EarCue`)
- [ ] A spoken or pointed move lands where meant (2026-11-05 evening: a move is the HOLD formation at the point plus the AI's
  `PushMoveToPoint`, the placement's road, since `QuickCommandMoveTo` ignores the point in VR): "Ashley, move up" with the
  left hand on a spot 5 m off, or the left grip let go on the floor there; she should walk to it and hold until it's calm,
  then come back. (`mevr voice say Ashley, move up`, log `squad orders: move to`)
- [ ] Landmarks (2026-11-05 evening, research/54 "Landmarks"): on a level with cover (Eden Prime's crates; the UNC20 drop zone
  has NO placed cover links, checked 19:50, and `open BIOA_PRO10` from its save did nothing: load an Eden Prime save),
  `mevr context` lists `L1 cover | left near level` lines (the game's own cover links within 25 m); "Ashley, get behind
  that crate" with the left hand on it, or "take cover behind the cover on the left", sends her to the slot on its far side
  from the enemies (log `squad orders: ... cover L1`). Every piece is called "cover" until the mesh words are learned; the
  objects walk every 2 s is a cost to read in the heartbeat. (`[SquadContext] landmarkRangeM`, `maxLandmarks`)
- [ ] The microphone's lag over your link: tap a controller on the headset while a recording runs with `mevr voice listen 5`;
  the tap's jolt in the poses against the click in the transcript's word times says how much tail `[Voice] tailMs` needs.
  (research/54 step 3)
- [ ] The model tier in play (`[Voice] llm`, llama.cpp and the fine-tuned GGUF in `ASI\voice\llm`, `model.gguf` since
  2026-11-05's run1: 93.9% exact on held-out synthetic lines): say something the rules refuse ("Garrus, you know what to do
  with the big one", "everyone, deal with the ones on the balcony") and watch the log for the model's answer and its time
  (the bench says about a second beside the game); the frame cost while it decodes (a perf probe during a few asks). Its
  misses are mostly which E group a description means, so the first real transcripts are the data the next run needs
  (`tools/voice-model/README.md`). (research/54 "The fine-tune")

## 2. Hands, body and the gun (session: VR mod for Mass Effect Legendary Edition)
- [ ] 2026-11-26 **palms up** (research/14 "The forearm's twist", lane WRIST1; all three games, the owner's candy-wrapper wrist):
  hold both hands up in front of you, weapon away, and turn them slowly palms down -> palms up -> back, then the same with a
  gun in the right hand: does the wrist keep its thickness, with the forearm turning along its length? Is any twist now visible
  half way up the forearm or at the elbow instead (say which armour Shepard wears: the meshes weight the forearm differently)?
  Turn past palms up as far as you can: no sudden flip of the forearm. A/B: `mevr armik twist off` (the old wrist) / `on`.
- [ ] 2026-11-26 **looking straight down at your chest** (research/29 "The collar cap"; ME3 first, where it was seen): when you
  can see "inside" Shepard's chest, say where you stand, how you lean and what armour he wears. On ME1 the N7 armour's neck is
  closed; `mevr collar on` puts a black disc in an open collar if one is found.
- [ ] 2026-11-26 **turning on the spot with the right stick** (research/29 "The turn past half a circle"; all three games, with
  the weapon away: a drawn weapon turns Shepard with you): stand still with both hands in front and hold the right stick for two or three full circles, both ways: do the hands
  and the body stay steady, without the jump every few seconds? Look down at the legs and hips while turning: they should turn
  smoothly with you.
- [ ] 2026-11-26 **quick grabs at the holsters** (research/19 section 14; all three games, the draw's wait ME1): reach for each
  hip and shoulder fast and squeeze as your hand arrives or just as it starts to come away: does the gun come every time? Does
  anything draw that you didn't mean (a hand brushing a slot while the grip closes for something else)? Cast a power with the
  weapon away, then grab the pistol at once: the gun comes about half a second after the cast, with the click (it used to take
  3.7 s, and a quick grab drew nothing). After the session the log's `holsters: right hand entered/left` lines say where the hand sat
  against each slot's centre.
- [ ] **The hands while walking** (research/84, lane HAND1; all three games): hold both hands in front and sweep them left and
  right while walking with the stick, then change direction, strafe, back up and turn with the right stick: do the hands stay on
  the controllers without the little stutter (they jumped off for a frame at every change of direction before)? Compare with
  `mevr armik next off` (the old behaviour). If a stutter remains while walking straight, note the frame rate (fpsVR or
  `tools/perf-probe.ps1` during the walk): research/84 section 6 says what reprojection does to the hands.
- [ ] **The base pose** (research/76 section 9; all three games; `mevr body base on`, or `[Body] basePose = 1`): stand still
  holstered for a second (it learns his standing frame), then look down and around: the body holds still under you (no idle sway,
  no fidget, no feet sliding), the shoulders and elbows don't bob when you walk with the stick (the legs still walk the game's
  walk), drawing, firing and casting don't bend the chest, a crouch puts the body down to your head with the knees bent; the pose
  itself looks natural (arms, collars, the hand on the gun after it learned the grip), and nothing pops when you start or stop
  walking. Compare with `mevr body base off`.
- [ ] **A seat is a place** (research/76 section 11; first-person scenes: ME1's dancer's seat at Chora's Den with `[Cinematics]
  conversations = world`, ME3's Purgatory booth after the fourth drink, any sequel scene that seats Shepard): while he sits down
  the view stays; then one short dip and you are in the seat at your own seated eye height (not floating, not inside the chest);
  getting up the same way back. Compare with `mevr convo seat follow` (the old view that rode his sit-down).
- [ ] **Seats: your body under your head, as in the Mako** (research/76 section 12, lane SEAT2; the owner's report of 2026-11-21:
  "my body didn't correspond to my head, it was using Shepard's sit"; same scenes as above): seated, look ahead then down: no
  shoulder or back of Shepard's head in front of you; his hips on the seat right under you, his thighs ahead and his feet on the
  floor (knees up on a low seat or the floor), your arms on the controllers; lean forward, sideways and back: the spine follows,
  the hips stay on the seat unless you lean far; turn your head and shoulders: the body turns with you. The log says it every 2
  s: `arm IK: seated: Shepard's head bone N m from your eyes` (about 0.13 m on target). The Mako's seat should look exactly as
  before. Since 2026-11-25 (section 12.4) the view sits at his upright seated head over the seat, not the sit's leaning head:
  the line should read `hips ~0.1 m from under them` and no `bend 62`; `mevr convo seat upright off` is the old view.
- [ ] **ME2's vault keeps the base body** (research/76 section 11.4; `tools/le2-halcyon-run/vault.ps1`, the owner's barrier):
  vault looking down: the body stays under the level view, the legs tuck up over the barrier and come down on the far side, no
  third-person body for the 0.7 s of the move, the hands on the controllers; nothing pops at the start or the end. Compare with
  `mevr body base traversal off`.
- [ ] **Walking legs: compare `[Body] baseMovingLegs = steps` with the game's** (research/79; all three games; `mevr body base legs
  steps` / `legs animation` for the session): walk and run with the stick looking down, back up, strafe, turn on the spot, take a
  real step: do the planted feet stay put, do the steps keep up and look like walking (cadence, step length, the lift, the toe-off),
  and does the body's dip for the feet's reach (up to 15 cm while walking, the knees bent) look right or too crouched? Which do
  you want as the default? Since lane STEP2 (research/79 section 6.4) the run's steps are shorter and quicker where the straight
  legs couldn't reach (ME3: up to 3.4 steps a second at a run, 2.8 before): does the run's cadence look hurried?
- [ ] Arms fully out, then the gun at the cheek: the hands stay on the controllers, the elbows bend naturally, the arm
  length feels right, a gun at your face isn't pulled off your eye. (research/14 "Reach")
- [ ] Take the gun with your left hand anywhere along it: no zoom, no camera jump, no gun swing at the grab.
  (research/14 "Two-handed grip")
- [ ] Turn your real body 90 degrees, step, lean, walk sideways and backward: chest and hips face your way, Shepard steps
  under you; any moonwalking legs, neck stump looking steeply down, or view judder? (research/29)
- [ ] 2026-11-18 hand contact (research/73, `[HandContact] on = 1` by default, every game): reach into a squadmate's chest,
  shoulder, head and arm: the drawn hand stops at their body and slides along it, no snap through to the far side, a click on
  contact and a hum while pressed. Push the gun into someone: it stops too (the aim follows the controller). Too strong a
  hum, a hand stopped short of the body, or someone you can still reach through (another race's rig: `mevr contact people`)?
- [ ] 2026-11-24 the gun in the hand stops (research/73 section 5; `[HandContact] gun`, `walls`, `otherHand` on by default,
  every game): push the muzzle into a wall, a crate and a squadmate's chest, and sweep the barrel through someone: the gun stops
  at the surface and slides while your hand goes on, and the shots leave the gun where it is drawn. Rest the left hand on the
  barrel: it stays on top instead of sinking in, and still takes the foregrip on a squeeze. Does a gun stopped at a wall read
  as solid, or as lag? Any wall where there is none (`mevr contact`: "a wall in the gun's way" in open space)?
- [ ] 2026-11-24 the gun in either hand (research/89; `[Controls] eitherHand = 1` by default, every game): with the weapon
  away draw with the left grip at each holster; pass a rifle and a pistol both ways (both hands on it, let go with the gun
  hand); fight with the gun in the left hand: the left trigger fires, X uses, Y sends the squad, the right trigger is the
  squad's wheel, A opens the power wheel at the right hand, grenades and the radio on the right; the sticks unchanged; the
  buzz in the hand that holds the gun. Does the left hand's hold look right (fingers round the grip, not inside the gun)? Are
  the mirrored buttons the right mirror, or should some stay put?
- [ ] 2026-11-18 the eyes inside the body (research/29 "The eyes inside the body"; `[Hands] crouchBody = 1`, on by default,
  read live): squat a little (10-30 cm, not deep enough for the game's crouch), bend at the waist to look at the floor, and
  look straight down at your chest, standing and squatting. You should see Shepard's chest and legs below you with his
  knees bent and his feet on the floor, never the inside of his collar or armour; the body follows smoothly down and back
  up. Compare with `crouchBody = 0` (the old way: the eyes sink into his neck). A kneel on the floor and looking straight
  down at the collar are the known leftovers: say whether they show.
- [ ] 2026-11-19 `crouchBodyUp = 1` (on by default since the owner's yes, research/29 "The body up to a standing head"): stand
  and press the left stick click (Shepard crouches by the game): his body comes up under your view, legs nearly straight, his
  hands on your controllers, feet on the floor; crouch deep enough for the game's crouch and come halfway up, and draw a
  weapon standing: the same. Does the straightened-legs crouch look odd, and does cover behind a low wall still count?
- [ ] Holsters: draw from every slot (the right shoulder without hitting your head; the left-hip shotgun doesn't catch a
  resting hand). Hold the gun through a long fight: grip fatigue, slips, the 0.3 s grace. (research/19 sections 3, 5)
- [ ] With the weapon away, melee, a grenade, the weapon wheel, the holster key and the trigger don't draw it (a buzz,
  except the trigger): how do the refusals feel? (research/19 "The trigger's draw")
- [ ] Holster buzz: does its pitch rise as your hand goes deeper, on the PS VR2 and on the Quest? Bend at the waist: do
  the low slots drop too far? (research/19 sections 7-8)
- [ ] The weapon drawn: the view doesn't turn during a first draw's blend; walking drawn starts and stops like exploring.
  (research/38 B, C)
- [ ] Fingers: with the weapon away, grip and trigger close the fingers into the palm (not backward, not through it);
  with a gun, the right index rests along the frame. Make an open hand, a point and a thumbs-up: does the PS VR2 Sense
  report its touch sensors at all? (research/43)
- [ ] Vent: on a hot gun, squeeze the receiver with your left hand and rack back fast: heat gone, both hands pulse, the
  game's cool-down sound. The zone fits the pistol's slide and the rifle's receiver; a cool gun's receiver is still the
  two-handed grip; a hot gun still lets the left hand take a grenade. (research/45 sections 1, 4)
- [ ] Grenades: the delay after you let go, the disc leaving from your hand, a lob over cover landing where you threw,
  the throw animation with arm IK. (research/20 sections 3-4)
- [ ] Calibration on each controller type: the rifle step finishes, the far orb is in reach, the cyan ring sits where
  your hand feels it. PS VR2 and a Quest over Steam Link get different calibrations. (research/25 sections 4, 8-9)
- [ ] ME2 (lane C, research/le2-vrik.md, checked on the fake headset 2026-11-14): Shepard's arms on the controllers, the
  gun in the right hand, shots along the barrel, no camera recoil (pitch held, the yaw kick removed), the gun kicking in
  the hand instead. In the headset: do the hands and the gun sit where yours are, does a shot hit what the barrel points
  at with the gun held well off the view (the start on the barrel's line, behind the muzzle), and does any shake remain?

### The game's start (session: release blockers)
- [ ] Launch the game with the headset on: the boot and logos on the flat panel, then the title, the camera flight after a
  key and the main menu on the 3D cinema screen, fixed in the room like a monitor: turn and move your head and the picture
  inside stays still (no panning with the head), the planet scene with depth behind the screen. The load's movie on the flat
  panel, no flash of the world after the key, then the level in VR. (research/56 "The front end on the 3D screen",
  checked on the fake headset 2026-11-05)
- [ ] ME2 cinema (M5, [replay and evidence](../research/le2-cinema.md)): play the Freedom's Progress shuttle conversation and
  its cutscene. Turn and lean to check that the screen stays in the room and the director's framing stays inside it. Check
  close-ups, reply text, floor and horizon, the 3D and flat choices under Comfort, and the fade back to gameplay. Check for
  discomfort or stutter at the headset's own refresh rate. With a pre-Veetor checkpoint, verify the prompt stays readable
  and that each controller trigger takes its matching native interrupt only while the prompt is available.

## 3. Aiming, sights and scopes (session: Weapon-specific scope models)
- [ ] The sniper rifle pushed into the shoulder, then held out at arm's length: the picture stays both ways (the gun moves off
  the shoulder by itself, up to 15 cm: comfortable?), no white glow from the lens while raised; the rifle's red dot stays with
  the eye at or past the housing; after drawing any gun, no game crosshair beside the hand reticle. (research/21 section 19)
- [ ] Calibrated (Body & calibration), shoulder the rifle and the sniper: the dot and the scope are there at once and stay
  while you shift your cheek; lowered off the shoulder they go. (research/21 section 20)
- [ ] The rifle's red dot at an ordinary raised hold (not pressed in): it shows, on the sight rather than beside it, and
  the shots land near it. (research/21 section 21)
- [ ] The rifle's outline (ring) and its red dot always together at any raised hold; pushed in past the window the dot
  stays; lowered, both go. (research/21 section 22)
- [ ] Raise the sniper rifle: the picture only at the eye (never at a casual hold), no on/off flicker, the eye reaches
  the eyepiece; lowered, the gun eases back. (research/21 section 15)
- [ ] Under the scope, flick the right stick forward and back: the zoom steps 3.5x / 7x with a tick; the reticle reads.
  (research/21 section 16)
- [ ] The scope's real zoomed render: sharp, upright, not mirrored, the reticle on target; the world stays put when only
  your head moves and follows the gun without lag. A black speckle in dark areas is known and kept for now
  (`[Sights] scopeCapturePost = 0` removes it and the grade); say if it bothers you. (research/39 sections 10, 12)
- [ ] The assault rifle's red dot at the cheek: shows without hunting, lines up. Close each eye in turn: the dot and the
  scope show in the aiming eye only, on SteamVR and on the Oculus runtime. (research/21 sections 7, 11)
- [ ] The assault rifle raised to the right eye: you see through its sight housing (the target and the dot in a round
  window, the box around it; with the left eye closed too); the gun stays where your hand puts it (no sliding by itself);
  the dot doesn't blink, also when the support hand's aimed fire comes on. Say if the window's edge or a near object in it
  looks shifted. (research/21 section 17, built 2026-11-05)
- [ ] Shot groups: the pistol at 10-20 m on the dot, the sniper at 5 m and 20-40 m on the crosshair, no drift to the
  right. (research/21 sections 9-10)

## 4. Moving and comfort (session: VR mod for Mass Effect Legendary Edition)
- [ ] ME2's vault (lane E, research/le2-traversal.md; built 2026-11-14, checked on the fake headset): load the VR Shepard career's
  Save 4 (Freedom's Progress), walk to the low wall of the spaceport (`CoverLink_10`, about 28 m from the start; or `mevr traversal
  place CoverLink_10 0 0.25`), gun drawn and held, stand square to it and double-tap A: one vault, no cover snap. Judge: is the
  standing distance the game asks for (within about 0.39 m of the slot, facing within 45 degrees) findable without the cue, and
  with `[Traversal] cue = 1`? Is the view's rise over the wall (about 0.5 m, smooth, level) comfortable as the game moves it
  (`view = game`, today's), against `view = level`, `mask = vignette` and `mask = blink` (each in `ASI\LE2MEVR.ini [Traversal]`,
  read live)? Where are your hands and the gun during the move and the second after it (the body's landing crouch)? Does a single
  A ever do anything near the wall? Seated and with the left hand on the gun too (both hands vault since 2026-11-16: does the
  zoomed view through the mantle feel right?). With the floor lock (since 2026-11-16 the
  eye rides the game's camera through the move and joins the floor-locked height once that camera has settled, about 0.8 s
  after the landing; research/le2-traversal.md "The floor lock through the vault"): no drop, bob or second rise at the landing?
- [ ] 2026-11-14 the idle sway (research/72; `[Hands] steadyIdle = 1` in ASI\LE1MEVR.ini, off by default until this
  check): stand still and look down at Shepard's feet for 30 s: they stay planted (without it they slide 2-3 cm, 16 cm in an
  idle fidget, while the hips stay under you); then walk off and stop: no jump or skating as it blends in and out. Compare
  with `steadyIdle = 0` (the mod reads the file live). While in the headset, the audit's untraced states (research/72 "To
  trace next": a gun drawn, firing, a cast, crouching, near people) can be traced from here with `mevr camera trace`.
- [ ] Camera shake (research/71, built 2026-11-12, not yet run in the game): firing a rifle and a shotgun, and the Mako's
  jets, with Comfort > Camera shake Off: does the world stay still? Low: a slight shake, not uncomfortable? Running and
  sprinting with Running sway off: no sideways sway or roll of the view? If the sprint still sways, research/71 section
  3.4 says what to check next.
- [ ] Crouch for real in combat: does the view drop below your own eyes (the floor seems to jump up)? Walk into walls:
  no cover snap. (research/23, research/38 B)
- [ ] VR cover: crouched behind a crate with enemies in front on Normal, do their hits stop hurting, and do they hurt again
  as soon as you raise your head over it to shoot? A flanker's hits always hurt. `mevr cover test` and the `vr cover:` log
  say what each shooter sees. Is 1.2 m (`[Cover] reachM`) right for tall cover you stand beside? Built 2026-11-05; the
  damage path measured on the fake headset with a scripted hit (no damage covered, full damage exposed); real enemy fire and
  the head raised over low cover not yet seen. (research/23 section 6)
- [ ] VR cover crouched (2026-11-19, the owner's yes; research/23 section 7.8, every game): behind a low wall (about 1 m, ME2's
  Freedom's Progress courtyard), crouch with L3 standing tall, then seated, then by your own natural crouch: do the hits in
  front stop hurting (the log's `vr cover: a hit ... | judged from Shepard's crouched head ...`), and hurt again when you
  stand (L3 or up)? Does it feel fair that Shepard's crouch, not your real eyes, decides?
- [ ] 2026-11-27 the crouch at cover (lane CRCH1, research/23 section 10; ME2 and ME3; seen on the fake headset): ME2's Lazarus
  tutorials from a new career: walk up to the first crate, step toward it and crouch for real (the tutorial goes on: the
  canister explodes); crouch first, then walk to it with short pushes of the stick with the weapon away (Shepard stands to walk
  and crouches again once you stop: never left standing while you crouch); the barricade (LS15) and the observation room
  (LS25) the same; seated, with L3. ME3: crouch with L3 or for real behind a low wall in a fight: do the hits from beyond it
  stop hurting (`vr cover: ... judged from Shepard's crouched head 0.80 m ... (his head in the game's own low cover ...)`)?
  And ME3's Earth prologue's cover moments (not reached on the fake headset).
- [ ] Snap turn at 30, 45, 60 degrees, standing and walking, drawn and holstered: no hand or shoulder lag; nothing turns
  in the Mako, wheels, scope, cover, conversations or menus. (research/31 section 8)
- [ ] The vignette: shape and strength comfortable, the HUD and sights above it. Walking toward the left hand goes where
  it points. (research/31 sections 3-4)
- [ ] Recoil taps in the right hand (and the left on the two-handed grip); a stick turn past an enemy keeps its speed.
  (research/24 sections 4-7)
- [ ] Life-size stereo: close each eye in turn on fog, light shafts, flares and the sun: the same place in both eyes,
  nothing popping in at the edges; faces and the wheel fuse in conversations; the pistol and doors look the right size.
  (research/30 section 6)
- [ ] Head-pose latency and judder with `earlyFrameWait = 1`. (research/22)

## 5. Menus and the HUD (session: VR mod for Mass Effect Legendary Edition)
- [ ] Our menu: the glass look, the text size at 1.3 m, the pointer's feel, the pause. (research/28 "Open")
- [ ] Report a bug (research/100 section 5, 2026-11-29): the top bar's button; Speak, say a sentence, Stop: the words show
  and read right; Save says "Saved"; after quitting, the issue page opens filled in with the reports folder beside it; the zip
  holds REPORT.md's "The moment" (the level, the weapon), the world-only eye images and recording/recent.mevrrec, which
  replays the 30 s before the menu (`tools/replay.ps1`). Squad orders work again after the menu closes.
- [ ] ME2 (lane D, research/le2-menus.md, checked on the fake headset 2026-11-14): our menu opens with `\` and with both
  sticks held, Ctrl + `\` opens Halcyon's own; the greyed-out rows read as "not yet"; the game stays paused while it's open;
  Game menu opens the Mission Computer; the guided calibration runs through and the guns follow it.
- [ ] ME2's omni-tool (lane D2, research/le2-menus.md "The rail on ME2", "ME2's omni-tool"; checked on the fake headset
  2026-11-15): the rail at the left wrist with ME1's art, its entries by fingertip, Close closing ME2's pause-menu pages; ME2's
  orange gauntlet on the forearm while the rail is open: does its 1.8 s restart (ME2's effect is a 2 s one) show as a pulse or
  a flicker? The tap is at the controllers until ME2 serves the HUD pieces (then on the drawn forearm).
- [ ] ME2, the both-sticks hold first (the owner, 2026-11-14: "always prioritize the L3 + R3 stick click"; research/le2-menus.md
  "Opening the menu"; unit-tested in `TestStickChordFirst`, replays never count as the hold): with live controllers, L3 + R3
  held 0.4 s opens and closes our menu in play, in cover, sprinting and in the Mission Computer, whichever click goes down
  first, and the game does nothing with either click meanwhile; L3 or R3 alone still does its game action (100 ms late); a
  quick tap of both takes a snapshot. Needs lane B3's ME1 pad merge on ME2 with `Options::gateRightClick` set.
- [ ] Use with A by looking: crates, lockers, doors, squadmates without turning your body; the label floats above the
  object, readable but not in the way; too narrow at the edge of your view? (research/40 section 4)
- [ ] The game's menus by pointer (inventory, pause menu, journal, map): the dot under the ray, the hover follows, the
  trigger clicks; the right stick scrolls the journal; on the map click, drag and zoom. (research/42 section 5)
- [ ] The wrist status: tune `wristOffset` / `wristWidthM` until it sits on your forearm; portraits readable at 8 cm.
  The gun's heat strip readable at arm's length; the sniper scope doesn't hide it. (research/41 section 7)
- [ ] A cutscene running into a conversation, menus over a flat screen: the panel is placed once in front of you.
  (research/15 "World-locked flat panels")
- [ ] The Tower of Hanoi puzzle (Mira's, likely Noveria's Peak 15), Quasar and the toxin cure: their instructions in view on
  the HUD panel; the Saren fight's timer still where it was. (research/53 section 5.1, the 2026-11-12 report)

## 6. Picture and performance (session: VR performance optimization)
- [ ] Depth of field and bloom off (all three games, 2026-12-10, `game/LensEffects`, docs/systems/stereo-and-image.md "The
  game's lens effects"): in ME2's skycab chase and any ME2 level, is the far scenery sharp now, and is the picture still
  graded (not flat or grey)? In ME1's Mako, the cockpit's light panels read white without bloom's warm glow: fine, or
  keep bloom (`[Display] bloom = 1`)? ME3 anywhere with visible blur left (a camera's own depth of field)?
- [ ] Held visibility in a fight (ME2 and ME3, 2026-12-08, research/125 section 7e, `[Performance] heldVisibility`, 2 by
  default since 2026-12-08): in the PS VR2, ME3's Firebase Dagger or ME2's warehouse fight, is the stutter less, and does
  anything appear a frame late (a wall, crate or trooper popping in as you turn or as a door opens)? Compare in the menu:
  Advanced > Performance > Experiments, **Draw burst limit** Off / Standard / Strict (taken within a second, each game its
  own): is Strict smoother still, or more popping in? (Section 7g, by script on the PS VR2 under a turning head: no draws
  held back that should draw, either budget.) Also: the row greyed on ME1, and the pick kept after a restart.
- [ ] The Render resolution slider (all three games, 2026-12-06, research/60 "The resolution slider"): Display > Render
  resolution drags 50% to 120%; the target line follows while dragging, the Performance row shows Custom off 100/85/75 and
  the mode's name on them; after a restart the game renders the size the row said (the renderer's log `recommended eye
  image` and the target). On ME2/ME3 with DLSS on, the slider moves the full-resolution target and the preset's input follows.
  110% or 120% on ME2: no "VR paused ... per-eye limit" line any more.
- [ ] ME2 on the second PC with SteamVR (the 0.5.2 lag of 2026-12-06, research/123): once a build with the reports' frame
  timing is on it, play ME2 at Freedom's Progress until it lags, open our menu and send a bug report. REPORT.md's "Frame rate"
  section says who set the pace (Halcyon's log showed a steady 60 fps against 90 Hz; on this PC the PS VR2 capture had the
  render thread draw-bound, research/123). Note SteamVR's CPU frame time and the desktop monitor's refresh rate beside it.
- [ ] The right edge when turning right (ME1, 2026-12-01, research/37 "The other eye's wedge", `[Performance] otherEyeWedge`):
  on the Normandy and in Eden Prime, turn the head right at a normal pace: walls, crates and people at the right edge of the
  right eye appear with the rest of the view, not a beat later; the levers line counts `the other eye's wedge`.
- [ ] `otherEyeWedge = 2`, the default since 2026-12-04 (research/111 "The wedge without its cost"): in the Presidium by the
  hanar, head turns as smooth as with 0 and nothing popping in at the right eye's edge. If something does pop in, 1 is the
  fallback (the owner: "tune it back if it's too aggressive"); the levers line counts `the second eye's wedge test`.
- [ ] `replayElide = 1` (ME1, 2026-12-04, research/118 "Results: stage 2", on by default since 2026-12-06): in
  the Presidium and at Chora's Den, head turns with the right eye showing nothing missing, flickering or wrongly textured
  that the left eye shows; the levers line counts `repeated state sets left out of each recording`.
- [ ] Head turns without microstutter (ME1, 2026-12-03, research/111, `[Performance] gameplayExactTag`): at Chora's Den and on
  the Normandy, turn the head slowly and steadily: the world holds still, no small jumps; then `gameplayExactTag = 0` in
  `ASI\LE1MEVR.ini` (live) for the old dialled tag, and back to 1. Afterwards `Select-String MEVR-TAGDEPTH` in
  `%LOCALAPPDATA%\MELEVR\MELEVR_Log.txt`: the headset's real split of pairs drawn one and two presents back.
- [ ] Flat screen -> world (2026-11-25, research/30 section 10, research/62 "The shadows' return"): the galaxy map's travel and
  return, a menu opening and a flat cutscene's end show black for a moment, never the last picture crossed; after a
  cutscene no shadows in one eye (the log's `the shadows are still as wanted` / `the game turned shadows back on`).
- [ ] The streamer view (updated 2026-12-12, research/49 "2026-12-12", docs/recording-promo.md): Display > Streamer desktop
  on (default eye-view mirror, `Full` + `Gentle`), record with OBS Game Capture on foot, in vehicles (Skycar/Hammerhead/Mako),
  with the omni-tool map and in a 3D cinema cutscene: check asymmetric binocular nasal-edge blend on Quest 3 / PS VR2 (no
  double-vision in the centre, smooth outer-left blend), vertical perspective (`Full` vs `Wide` vs `Tight`), roll-leveling /
  damping feel (`Off` vs `Gentle` vs `Strong`, never black borders), quad layers (HUD, sights, reticle) locked to the world,
  and near-zero headset FPS impact in fpsVR.
- [ ] Wear the PS VR2 at Eden Prime's heavy spot, on a Presidium walk and in a fight with today's defaults; Claude
  reads fpsVR and the frame probe. (research/35 attempts 41-43)
- [ ] Motion blur: in the first minutes after a cold launch and after each level change, does one eye smear on its own?
  (research/35 attempt 49)
- [ ] `sharePass = 5` (experimental) in a heavy fight: a strobing eye or objects jumping? (research/37)
- [ ] FSR upscale on and off at the same render scale: sharper than bilinear, no ringing, HUD text clean. (research/32)
- [ ] Shimmer (2026-11-23, the owner's report; research/87): FSR sharpness ships at 0.5 now. At the Presidium's trees and
  railings, 0.5 against the old 0.9 (Advanced > Performance > FSR sharpness, live), FSR denoise on and off, then Quality (full
  size, a restart). On the fake headset 0.5 halved the flickering pixels and Quality cut them 80%. Whether 0.5 looks too soft;
  whether what is left is Virtual Desktop's encoder (compare a still head with a slow turn).
- [ ] Display > Performance (built 2026-11-06, session: Performance modes): try Quality, Balanced and Performance at Eden
  Prime's heavy spot and in a fight, restarting after each (the render size waits for one; the row says so). Which holds 90
  Hz in fpsVR; how soft Performance looks (0.75 of the eye with FSR); pop-in from its culling and shorter grass; Quality's
  sharpness. Then change one lever in Advanced > Performance: the row shows Custom and names what differs. (research/60)
- [ ] Display > Performance on Mass Effect 2 and 3 (built 2026-11-27, lane BETA4; unmeasured there): the same three modes over
  the size, FSR, the grass and ambient occlusion (no cull, no dynamic shadows). After the first VR start's restart the row reads
  Balanced; Quality and Performance after a restart each: the frame rate in fpsVR at a heavy spot, how soft Performance looks,
  and whether grass or ambient occlusion visibly change anything in those games. (research/60 "The sequels' modes")
- [ ] Quest 3 over Steam Link: the headset name in `[MEVR-COLOUR] headset:`, the Quest profile against neutral (hold A
  to compare), banding on the grey ramp, black level and white point. (research/27 sections 5, 8)
- [ ] One cutscene with `cineFpsCap = 0` against the capped 45 fps: which judders less? (research/16)
- [ ] ME2's dark scenes (built 2026-11-14, session: HDR desktops / ME2 picture; research/le2-picture.md): at Freedom's
  Progress at night and on the Normandy's crew deck, in the PS VR2 neutral against the game's `gamma 2.5` (console) and
  against `[Colour] profile = custom`, `gamma = 1.10` in `ASI\LE2MEVR.ini`; on the Quest, ME1's `quest` profile against
  contrast 1.06, saturation 1.12, mid-tones 1.0, black +0.03 (custom). Which keeps the shadows readable without looking
  grey; any bands in the dark sky or ceilings.
- [ ] ME2 with Windows HDR on, the float frame (lane HUD1, 2026-11-29; research/le2-hdr.md section 10; the log says `the
  game's swap chain is ... format 10`): the HUD, the "use" prompt and the squad block on the body-locked panel in front of
  you, at one depth, not in each eye at one screen place; the panel's white as bright as in an 8-bit session (the HDR UI
  shaders' 0.757 undone); the world still in depth. ME3 the same once its float frame shows (not checked there).

- **ME3, first-person conversations (lane FPC-ME3):** Khalisah's interview at the embassies should open on the 3D screen (its
  speaker is hidden); the Prothean's moment there in first person, the wheel low in front; a Citadel rapid-transit ride after a
  conversation shown in the world should load normally (research/le2-conversations-in-world.md section 11).

## 7. Claude checks these alone on the fake headset (no need to wear it)
Ask Claude to run them when the machine is free; each is a console command, a snapshot, a replay or a probe.
- Hand contact (research/73 section 3, 2026-11-18): beside a squadmate with a hand replay held into them, `mevr contact
  people` lists them with 12+ capsules a side, and a snapshot shows `mod.handContact.hands[*].touching` and the drawn wrist
  off its controller; on ME1, ME2 and ME3.
- The gun's contact (research/73 section 5.3): the wall seen on ME1 2026-11-24; still to do on the fake headset: the gun swept
  through a squadmate standing beside the player, the free hand resting on the barrel, and ME2/ME3.
- The gun in either hand (research/89 sections 6-7): the pass, the left-hand hold, the holster and the left hand's own draw
  seen on ME1 2026-11-24; still to do: a shot from the left hand, the mirrored buttons, and ME2/ME3 (ME3's Prop01 [verify]).
- ME2's vault with the gun held (lane C2): `tools/le2-halcyon-run/vault.ps1 -Runs 3 -Mode tap` again on main after dc7c6f98
  (every tick's wrists within 0.15 m; 0.08 m at most on 2026-11-15), and `-Support`: the two-handed hold is refused by the
  game (the support grip's LT zooms the gun, `CanPerformMantle` tests it).
- ME2 with Halcyon's renderer (research/le2-renderer-integration.md "The first run on the fake headset", 2026-11-14:
  done on the fake headset): once the deploy installs `MELE2VR.ini`, the same run in the headset (head tracking, first
  person without K, the eye size, the pad from the controllers).
- Powers: the glow's render-thread cost; the self-cast powers (Barrier...) with the weapon away. (research/55)
- Melee: `mevr melee punch` with the weapon away: the pistol whip plays and hurts, no holster draw logged. (research/20)
- Right stick hold: the game's power wheel opens and closes from an input replay. (research/19 "Hold only")
- Mako: the cannon and the gunner against several woken enemies; `turretSeam` 1, 2, 4 one at a time. (research/47, 44)
- Cockpit panel by replay (the press, the swing's sign by the rules, the squares filling blue, `panel ask`'s three answers
  and the box at the windshield were checked 2026-11-05, research/48 section 27): the red refusals in a snapshot (press
  during the 30 s cooldown), the handle model's swing seen in a snapshot, the gunner's `(a hand works the cockpit's panel)`
  line (only logged when the gun was the player's before the press); the repair button's place on the desk shelf in a seat
  snapshot; the seat sampled too early (`seated with the head 0.00 ...`, 1 entry in 3; fixed in c330d4e: the line now ends
  `(N of M samples with a head offset)`); the fist on the handle's bar through the swing and the index pointing at the cap
  (2cac56e). (research/48 section 27)
- Squad orders: `mevr order` / `mevr say` / `mevr context` against woken mercenaries: the squad index base (is Shepard
  index 0?), `QuickCommandAttackTarget` honouring its target, the move point dropped along the swapped Rotation, HOLD
  keeping them put and `GetMemberFormation` reading HOLD back, retreat to cover (does the AI take the slot or stand beside
  it), the AI accepting re-orders every `reassertS`, `mevr context`'s type words, power names and cooldowns, `mevr say` on
  the compound sentence, a direction order's point (`mevr say "Garrus, go left"`: 8 m to the player's left), whether
  `BioPawn.PlaySoundSet(59)` (HoldingPosition) has a line for a squadmate, and the trace cost while a hold is kept.
  (research/54, every `[verify]` after the trace section)
- Galaxy map: the top level in the window, going back out a level. (research/51 section 8.1)
- Screens: the omni-gel override at an encrypted crate (`mevr skillgame`). (research/53 section 6)
- Voice (checked 2026-11-05 afternoon, research/54 "In the game"): the file feed through host, parser and dispatcher, the
  key terms, the acknowledgement's trace (a follow's bark is Shepard's own; a hold is answered by the squadmate; a move
  by our fallback line), the frame probe at the drop zone. Left: an attack's acknowledgement with an enemy present
  (Eden Prime's Save 7), the early dispatch of a settled partial (needs a long enough line), a probe at a heavy spot with
  the recognizer's thread priority lowered. The fine-tuned model's answers in the game: checked 2026-11-05 16:39 (`mevr
  voice say`, five refused lines, five sensible orders 0.7-0.85 s after the ask, research/54 "The fine-tune").
- Omni-tool screens: fingertip replays on Squad, Map, Journal, Codex and Computer; the squad member on the XMods screen
  and with a squad of three; Toggle Helmet where helmets come off (the Normandy) against the flat screen; the UI world
  capture's cost at a heavy spot. (research/57 sections 6-7)
- Spectator camera: head camera with `viewActor = 1`, the cost off / 1080p / 4K. (research/49)
- Citadel: a crowd spot with `sharePass = 0`. (research/50)
- Gun: the muzzle through a wall doesn't shoot through it; camera modes' hook-bone gap near 0. (research/14, 18)
- Wheels: the weapon and power wheels' crops in snapshots. (research/15)
- Sights: a snapshot per gun model under an ADS replay (window ring, scope picture, the sniper's lens glow); the near
  plane's log line. (research/21 sections 13-16) What moves in the tick the support grip's aimed fire switches (needs the
  game window focused, or the pad never reaches it). (research/21 section 17; the window itself checked 2026-11-05)
- Scope capture: picture checks against `scopeCapture = 0`, the frame checks under two Draws and `sharePass 5`, the cost
  and the dark speckle at the heavy cell. (research/39)
- Level camera under a firing replay; the logs of comfort, colour, the main menu and life-size stereo. (research/24, 27,
  28, 30, 31)
- Combat stance: the blend fix after a load, `drawRate` 1 / 2, crouch drop 0 / 1, `exploreStance` (off by default:
  ship or hide it). (research/38)
- Vent: the heat at which each gun overheats, from a firing replay. (research/45 section 1)
- Performance: the kept shader states level off, memory flat; ProcessEvent calls per frame. (research/35, 36)
- Reflection: `reflect: N of N checks agree`, then mark research/34's stages verified. (research/34)
- Installer: our loader on the real game (Steam, EA app), Repair after Steam's verify, Uninstall byte for byte; the
  Launch button; "Install after I quit"; Report a problem; the first start of a never-started game. (research/33)

## 8. The sequels, gathered from the plans (2026-11-16)
Headset checks the ME2 and ME3 plans named that had no line here (ME3 had none at all). Gathered for
[docs/trilogy-plan.md](../docs/trilogy-plan.md) "Headset-only checks"; T-numbers are its features. ME2's earlier lines
stay where they are (sections 2, 4, 5, 6, 7 and "The game's start"). Each needs the feature seen working by script first.

### ME2's moving hybrid, AFW mode 5 (2026-12-08; research/78 "A moving head")
In every build since 2026-12-08 (the one-click installer and `tools/play-latest.ps1` too); Display → Experimental Hybrid Stereo (writes
`[Stereo.LE2] alternateFrameWarp = 5`), then relaunch. Seen working by script on the PS VR2 (every frame warped, still and
turning; snapshots and probes), never worn.
- [ ] With DLSS Super Resolution, Full eye (research/78 "AFW with DLSS"; Hybrid now keeps it on offer): the one reconstructed
  eye a frame while walking and turning. Any ghosting or smear behind the gun or at each eye's outer third, and is it as sharp
  as DLSS on rendered stereo? Then the same at 120 Hz (SteamVR's PS VR2 refresh setting, yours to change).
  2026-12-08, the owner on the PS VR2: each eye's edges flicker, the middle is steady, less clear than expected (research/78
  "Open on mode 5"). Then on Quest 3 through Virtual Desktop: broken, each eye a different frame and the view frozen
  (research/78 "Broken on Quest 3 through Virtual Desktop"); Hybrid set back to off. Recheck there only after its fix.
- [ ] Hybrid on Virtual Desktop (the line above) can be rechecked now: its broken session had the same 2688x2880 UI draw that the
  foreign-context gate ended (checked by the owner with DLAA and without DLSS, 2026-12-08 23:05-23:15; research/78 "It held").
- [ ] 2026-12-10, the owner on the PS VR2 through SteamVR (build 9608ec8b, Hybrid on), three findings: (1) in the
  upper part of the view, against tall buildings, patches of texture (tiles) appear for a single frame (open, not yet
  reproduced); (2) a biotic's glow lights the off hand too, where no glow is; (3) fpsVR shows bad CPU spikes, and the view
  felt jittery with our menu open. ME2 runs b42ed507 since 2026-12-10 14:42, with the fixes for (2) and (3).
  Each needs a fixture and a measure on the fake headset before a fix (research/78 "Open on mode 5"). Otherwise the owner
  asked for Hybrid on ME3. (2) reproduced and fixed on 2026-12-10 (research/78 "The effects' depth under the hybrid": each
  eye's power VFX read the other eye's depth on alternate frames, which put ghost hand-shaped light on the floor). Recheck:
  hold a biotic's glow near the floor and the other hand. Is the light only where the hands and the floor really are, and
  does the floor's light still flicker (the open residue)? (3) found and fixed the same day (research/78 "The hybrid under
  our menu": with our menu open the Hybrid stood down and both eyes rendered in full). Recheck: open the menu in a fight
  with fpsVR up. Are the CPU frametime and the view as steady as with the menu closed?
- [ ] Hybrid on ME3 (2026-12-10, research/78-afw-trilogy-feasibility section 10; off by default, our menu's Experimental Hybrid
  Stereo row > Hybrid, then a restart): on foot in a fight (Firebase Dagger) and on the Citadel, turn and walk. Does it look like ME2's Hybrid, with no eye
  that swims, no far detail missing from one eye, and the gun and hands in both? Does it stand down cleanly into a conversation,
  the 3D screen and the game's own menus, and keep warping under our menu (b42ed507 on; ME3's install 310213ad predates it)? The same three findings as ME2's line above, if they show here too.
- [ ] DLSS on ME3 (2026-12-10, research/78-afw-trilogy-feasibility section 10.2): until main 9de3b27b, `dlssSr=1` with no
  saved DLSS size fell back to plain eye copies at ME3's 3072x2216 (no DLSS at all; the installed 39501f28 still does). With
  9de3b27b installed: LE3MEVR.log says `stereo DLSS: mode 1 3072x2216 to 3072x2216 per eye`. Is the picture sharp and
  stable, with and without the Hybrid? (This is DLSS at the render's own size, as anti-aliasing; picking a DLSS tier in our
  menu renders smaller for speed, and then the Hybrid's union window gets 75% of each eye's columns [verify].)
- [ ] Effects on the gun under Hybrid (`alternateFrameWarpEffects = 1`, 2026-12-09; research/78 "Effects that write no depth"):
  cast an ammo power (Incendiary) and hold the gun up against a wall, then turn. Do the flames hang on the gun in both eyes, not
  lie flat on the wall? Do they look as bright and crisp in each eye (the warped eye lays its own render's effects over; on the
  fake headset they came out a little softer and pinker)? Any flicker round effects as the eyes alternate? Also near a big
  effect (a YMIR's flamethrower, biotics): the warped eye then takes more of its own last frame.
- [ ] Hybrid's periphery with the union window (`alternateFrameWarpUnion = 1`, 2026-12-08): turn the head fast left and right.
  Is the ghosting at each eye's outer edge gone, and does the periphery still snap in? Does the picture look as sharp as before
  (each eye now spreads its columns over both eyes' views; research/78 "The hybrid's outer band")?
- [ ] DLSS Quality with the levers (research/78 "Exhausting DLSS", 2026-12-09): `dlssSrQuality = 0`, `dlssMipBias = auto`,
  `dlssSrSharpness = 0.5`, the render at 3488 x 1962. Walk and turn past the crates and the ground in Freedom's Progress: do fine
  textures shimmer or crawl (the bias), do edges ring (the sharpening), and is it as clear as without DLSS? The defaults since
  2026-12-09 (the owner's yes; DLAA left the menu): turning DLSS on in the menu now gives exactly this. ME1's fixed foveated
  DLSS gets the sharpening but no bias.
- [ ] Comfort: walk, turn and lean past cover in Freedom's Progress for a few minutes. Does either eye swim, shimmer at its outer
  third (filled from that eye's previous frame), or flicker as the eyes alternate?
- [ ] The near layer's edge about 1.1 m ahead on the floor, and the gun's glow and muzzle flash (warped at the depth behind them).
- [ ] Brightness: the two eyes' exposure should match (each eye's view state alternates between a full and a near render).
- [ ] The game's vignette is off in VR on every game (the owner's yes, 2026-12-08; `game/GameVignette`): do the edges of
  the view look right, not flat or washed out (ME1, ME2, ME3)?
- [ ] Mode 4 (warps only with the head still, rendered stereo while it turns): any visible switch as the head starts and
  stops moving?
- [ ] Not AFW, seen with it: the black wedge in the right eye while turning (mode 0 too; research/78 "Open on mode 5").

### The night of 2026-12-04/05: the vantage walk and the provisional body (session: First person dialogue fine-tuning; research/119)
- [ ] The vantage (`mevr convo vantage on`, off by default; research/119 section 4): a far ME3 scene that today cuts becomes a
  walk to a floor marker in sight of its people while the lines play. Is the marker findable, is a walk of 5-10 m with the lines
  playing comfortable, and does the scene read from where you stop? The runner found the place (1 of 4 far openings) but never
  walked it.
- [ ] The provisional body base (`mevr body base provisional on`, off by default; research/119 section 5.1): a fresh install
  (`mevr body base learn off`, `mevr body base relearn`) entering ME2's Lazarus scenes with the gun out. Shepard's body should stand
  still in the scene's frozen pose with no idle sway on the chest. Does it look natural, and does the first holstered stand
  replace it with no visible jump?

### ME3's prologue titles and text crawl on the 3D screen (session cine-me3, 2026-12-03; research/109 section 2)
- [ ] A new game (or the prologue's ChapterSave): "A BioWare Production" and then the "In 2157..." crawl show on the 3D cinema
  screen in the cinema's room, readable and at ease in both eyes, never as a black box in the world; the cutscene after it
  stays on the screen. Seen by script on the fake headset (snapshot 2026-12-03_15-58-09-067).

### ME2's and ME3's eye-different unlit bands ("shadows", black boxes through doorways; 2026-11-29; research/102 5d)
- [ ] The cause was the lights' scissor rects off each eye's frustum, not culling; the fix is `[Performance] scissorToEye`
  (default 1 on LE2 and LE3, a host change), checked on the fake headset with the Quest 3's eyes by an image oracle.
  In the headset, ME2 Lazarus: the first hallway's open door (the owner's `Save_0002`), the doorway at the top of the
  stairs and the two-panel misty door: the far room is lit alike in both eyes, no grey panel, black box or bar in one eye.
- [ ] ME3, Shepard's cabin (the owner's `Save_0091`), facing the door: the lamp over the model ships' display lights the
  whole wall, no straight horizontal cut with black above it (reproduced and fixed on the fake headset at the owner's eye
  size 2288x2448; both eyes had it). Pitch the head down and look for any other straight-edged dark band.
- [ ] ME2's title sequence flickers in the left eye only (the owner, 2026-11-30): not looked at; say whether it still does.

### ME2's left eye shimmering at the dialogue wheel (report 2026-12-02-221705-LE2; research/108, research/112)
- [ ] On the fake headset the eye-pair check found the Procer wheel (in the world), the start screen and the 3D screen clean:
  nothing we submit moves in one eye (research/112 section 5). In the headset, at the Procer intro's first wheel with the
  shimmer showing, hold the head still for a minute while an agent runs `tools\eye-burst.ps1 -Count 16 -HeadDeg 1 -HeadMm 10
  -Tag owner-wheel -Holder <agent>`: clean says the shimmer comes from the runtime's side (Virtual Desktop), a finding names
  the eye and the frames. Say also whether the shimmer is there with the scene on the 3D screen (the shipped default; the
  world is `[Cinematics] conversations = world`).

### The squad's idle looks and the squad's holster (session: Miranda posture, branch claude/miranda-posture-mass-effect-5a0daf, 2026-12-05; docs/systems/squad.md "The squad's idle looks")
- [ ] ME2, on foot with the squad, no enemies: holster your gun at the hip or shoulder. Does the squad put theirs away, and how
  long after? On the fake headset (`mevr weapon away`, Freedom's Progress) Jacob kept his pistol up for 90 s and the game held the
  henchmen's heads forward (their look-at at rank 99999, no target). Say whether that happens in the headset too.
- [ ] With the squad at ease, `mevr gaze on` (or `[Squad] idleGaze = 1`): do Miranda and Jacob glance about (at you, at each
  other, round the room), and look back when you look at one of them for a second? Too often, too rarely, too far? Off by
  default until your yes.

### The stock on the shoulder (the owner, 2026-12-02: ME1's sniper rifle "would almost go to my chest" aiming left; docs/systems/weapons.md "The shouldered stock")
- [ ] ME1, the sniper rifle, then the assault rifle and shotgun: shoulder it with both hands, keep the body still and sweep
  slowly from the right to the far left and back. The stock stays on the right shoulder and the gun pivots there toward the
  left hand; the scope stays on (the log's `sights: at the calibrated shoulder` doesn't flip off mid-sweep). Entering and
  leaving should ease in about 0.15 s (`support grip: the stock on the shoulder` / `off the shoulder`), not pop. Say if the
  right hand looks pulled off the controller too far, or if `[Controls] shoulderStock = 0` feels better. Needs the guided
  calibration's rifle step (no stock point: nothing changes). ME2/ME3 share it (built, not run there).
- [ ] The shotgun one-handed (the owner, 2026-12-02, biotic builds): hold it out in the right hand alone, pointed like the
  pistol: the barrel is level with where the controller points, not pitched down, and shots land under the reticle. Take it
  with the left hand: it eases onto the rifle's hold in about 0.1 s with no jump; let go and it eases back. Cast a power with
  the left hand while it's held. `[Controls] shotgunOneHanded = 0` brings back the old hold. ME2/ME3 share it.

### The pistol in the hand from the grab (report 2026-11-29-172408-LE2; 2026-12-02; docs/systems/weapons.md "Body holsters")
- [ ] ME2: draw the pistol from the right hip a few times, watching the hand: the gun is in it from the grab, with no
  empty-hand frames before the draw animation catches up. On the fake headset the log's attachment moved from 46-56 ms after
  the grab (8 draws before) to 6-8 ms (`holsters: the pistol put in the hand ... (SwapDrawAnim ...)`). Then the rifle
  from the shoulder with the pistol out (a switch), and ME3 the same (built, not run there). `[Holsters] swapAtGrab = 0` brings back the old timing.
- [ ] ME2 again after the owner's "the pistol didn't seem to work like you described" (2026-12-02): the hidden gun was Halcyon's
  ME2 `hideWeapon` in the unarmed camera states, held through the ~0.5 s blend into Combat; now off in every state. Unarmed, the
  holstered guns on the body now show too (as on ME1 and ME3): say if one sits in the view.

### First Aid at the chest, ammo on the gun, the arm's energy from the elbow (the owner, 2026-12-02; docs/systems/powers.md)
- [ ] ME2: equip First Aid: the card says hand to the chest, then the left trigger. The trigger away from the chest says "Hold it
  to your chest" and casts nothing (the game's own trigger shortcut no longer casts it); on the chest it casts at once. Then
  Shredder Ammo (and Incendiary): the card shows the slap onto the gun, and a slap casts it.
- [ ] ME2 with the Biotics tile: the energy on the forearm fades in from the elbow instead of stopping at it.
- [ ] ME1 or ME2, Biotics equipped: the new arm (research/106, on by default since 2026-12-02 at the owner's "keep everything about
  the new design"): the emblems in a line down the armour and the strands round it the whole time the tile is equipped; unequip
  it (or pick No power) and the arm goes back to plain armour at once. With Tech: the omni-tool on the forearm with orange
  emblems. To compare the first energy: `armEnergy = both` (or `old`) under `[PowerWheel]`, then look at the forearm. Does the
  arm popping in and out with the tile want a fade?
- [ ] ME3, Biotics equipped (an Adept or another biotic class; since 2026-12-03, research/106 "ME3's arm"): the same arm on ME3's
  armour, badges down the forearm, strands round arm and hand; no stutter the moment it first shows (the icons now paint in the
  background: each badge's icon may appear a moment after its badge). Seen on the fake headset with the N7 armour only.

### ME2's Biotic Charge: the hit as you land, and why it refused (the owner, 2026-12-02; docs/systems/powers.md "ME2's Biotic Charge")
- [ ] Charge at targets near and far (6 m, 20 m, past 25 m). Every Charge that Shepard refuses now buzzes the refusal and the log
  says why (`biotic charge: the game refused the Charge ...: <why>`: no place to land, no clear line from the camera, not drawn,
  not hostile). Claude reads the log afterwards; nothing to note in the headset but which tries felt wrong.

### Walking in the sequels' first-person scenes (lane AUD3, 2026-11-28; the owner's rule since lane WALK1; research/97 5.6, T49)
- [ ] ME3 with first-person conversations on, at the Citadel (Avina at the Refugee Camp, Sommers at the Presidium): walk with the
  left stick while people talk (the wheel down): you stop at ledges and walls, a step away from people (not in their faces), never
  out of a seat; streaming volumes no longer stop you (`worldMoveTriggers 2`); with the replies up the stick only steers the wheel.
  Say whether the stops feel right.
- [ ] A scene with the game's black screen (a fade between two places): the stick is held while it is black and for a moment after,
  then walks again from where the game put you.
- [ ] A conversation on a moving lift (ME3's prologue elevator held in the world, or a lift in a hub): the stick is held while the
  floor moves, and walks again once it stops.
- [ ] A drink at Purgatory's bar: the stick is held while your hands have the glass (you can't walk away from the bar mid-drink).
- [ ] A walk-and-talk held in first person (a scene whose lines walk Shepard; ME3's `proear_anderson_debris_m`, Grissom's
  `cerjcb_facility_walkntalk_m`): the walking area follows the scene's walk, so you can walk along with the people and fall
  behind without stopping at the 4 m edge where it began.
- [ ] 2026-11-30 The ledge's edge on all three games (lane WALK2; research/le2-conversations-in-world.md section 23,
  docs/systems/conversations-world.md "The ledge's edge"): in a first-person conversation, walk toward a drop (ME1: Wrex at Fist's,
  John02 slot 87, backward toward the edge; ME3: Avina's platform at the Refugee Camp) forward and backward. You stop a short step
  before the edge with the floor still under your view, never looking down over it; stairs and small steps are walked as before.
  Say whether the stop comes too early. (Claude checked the stops by script; the feel is yours.)

### The Hammerhead (T35; the chase camera by default since 2026-11-28, the owner)
- [ ] ME2's Firewalker mission (`BioD_N7DriveBy`, installed by MEVR Setup): drive with the default chase camera (comfort, the
  view's height, the turret). Then **Controls → Hammerhead cockpit → Sit in the cockpit**: the seat's fit and eye height, the
  throttle and stick in your hands, the forward display. Say whether the cockpit may become the default.
- [ ] In the cockpit, click the right stick: a screen fills top-down from the roof's edge to the dash with the gun camera's
  picture along the cannon's aim (30°, then 12°, 5°, then back to the window), the red cross over its centre, `FWD OPTIC` and
  `FOV 30°` across its top, a blue film and faint scanlines over it (v057, 2026-12-21), inside a dark bezel with a header strip
  while its blue light rises on the roof, the dash and the walls and fades when it rolls back (v058). Whether the light reads
  as the screen's and the cabin as one with the picture, whether it is tall enough now, whether
  it reads as a display without the film dimming the picture too much and without the scanlines shimmering, whether it lines
  up with where the shots land, whether R3's double click (the recenter) stepping it twice bothers you
  (docs/systems/mako.md "The Hammerhead's gun-camera zoom").

### ME3's HUD pieces, the sequels' draw after a cast (lane BETA12, 2026-11-28; T41, T25)
- [ ] ME3 in a fight (the combat fixture or a mission): your shields and health on the back of the left wrist (a look at the
  watch), the ammo counts and the gun's picture on the rifle over the receiver, the pistol's beside its slide; neither left on
  the HUD panel. Raise the gun to the eye: its panel leaves the gun for the HUD panel, back when lowered. Whether the squad's
  portraits read on the wrist (research/41 "ME3's HUD pieces").
- [ ] ME2 and ME3: cast a power with the gun put away and grab the pistol at the hip at once: it comes out as soon as the cast
  lets it (the click with the gun, not before), never a click with nothing in the hand (research/19 section 14 "The sequels").

### The cast off the body (lane BETA10, 2026-11-28; research/76 section 14, T55, beta blocker B5)
- [ ] ME2 and ME3, a gun drawn: cast Throw, Pull and Warp with the left hand. Nothing of Shepard's body crosses the view (ME2 no
  longer throws the view back behind his body); the right hand stays on the gun and the gun in the right hand (ME3's rifle no
  longer swings across the view); the power still flies from the left palm at the same moment. Seen on the fake headset by numbers
  and contact sheets; the look and the feel are the headset's. `mevr pose covers cast off` and `mevr body base borrow off` are the
  broken runs for an A/B.
- [ ] ME2, right after loading a fight with the gun out: the body (spine, shoulders) stands still from the first second (the base
  pose borrowed from a saved one until Shepard's own is learned; before, nothing held it until the gun was put away).

### Lazarus's later tutorials (lane BETA5, 2026-11-27; research/le2-tutorial-gates.md "Lane BETA5", T31, T39)
- [ ] ME2, the server room (LS36): hold the left trigger, the game's weapon wheel opens; the left stick to the heavy weapon and
  A equips it; the tutorial moves on (seen by script: the left stick at 225 degrees and A). Is the wheel's left stick and A
  natural in the headset, or does it need a hand route (the owner's call)? **Answered 2026-12-03: a hand route**, below.
- [ ] ME2 (LS36) and ME3 (a heavy weapon carried), the heavy weapon off the back (`[Holsters] heavyBackGrab`, docs/systems/
  weapons.md): both hands over the shoulders: a triple buzz on both hands; both grips squeezed together draws it (both hands
  click); one hand alone there still draws the rifle or sniper. LS36's tip reads "Heavy weapon: reach both hands over your
  shoulders..." (not the wheel's), and the tutorial moves on after a back grab (its gate polls the equipped weapon). Are the
  zones (the shoulder slots, 0.24 m), the 0.5 s window and the triple buzz right?
- [ ] ME3, the heavy weapon as loot (`[Holsters] heavyLoot`, docs/systems/weapons.md; a heavy weapon carried, e.g.
  `tools/qa-combos/specs/le3-heavy-loot.json`): switch to a rifle and back by the wheel, the launcher is never thrown; let it
  go over your right shoulder: on the back (a click); draw it with both hands and let go in front of you: it falls from your
  hand and lies on the floor, not in it or in a prop (seen by script 2026-12-03 on open floor: at rest 0.4 s later); reach down
  and squeeze at it: back in your hand (or the game's A). Does it feel right to drop by letting go anywhere but the back
  (the owner's choice), and does a weapon dropped against a wall or crate stay reachable?
- [ ] ME2, the grenade launcher in hand (LS36-LS37): it sits in your right hand, grenades leave its barrel along it (not your
  chest), the left hand takes its front, and the four mechs can be fought; is the muzzle's place (the front of its model's
  box, an estimate) right? (research/le2-tutorial-gates.md "The cause", report 2026-11-29-193625-LE2)
  **The let-go, seen 2026-12-03 (the owner):** letting go of the launcher put it away and the wheel equipped it again: ME2
  keeps its heavy weapon, so ME3's keep-in-hand rule (switchLosesHeld) stays ME3's.
- [ ] ME2, the catwalk's Pull tutorial (LS65): the fight starts with Shepard standing where the scene put him, never in the game's
  cover (seen by script, also loading a save made there); then Jacob's Pull by order: by voice ("Jacob, pull") or on the game's
  power wheel (the right stick click held, the left stick toward Jacob's Pull, A). Both cast by script (lane BETA6); is the
  voice heard in a real room, and is the squadmate's power easy to find on the wheel at the hand?
- [ ] ME2, the medi-gel tutorial (LS85): First Aid from the hand wheel (a push with the open left hand), after Wilson's
  conversation and the medi-gel station; passed by script (lane BETA6). Does the coach card say how to cast it?
- [ ] ME2, a bypass on the wrist (B6, lane BETA6): finish one with the left stick and A (by script the stick moved the selector
  and A started it, but a script can't read the nodes in time). Is the whole screen in view (by script it stood half outside
  the view to the left)? The fingertip doesn't play it (after the beta).
- [ ] ME2 and ME3, the tutorial hints hidden (2026-11-30, `game/TutorialHints`, docs/systems/game-ui.md): Lazarus's cover and
  vault hints (LS7, LS15) no longer show; the barricade at LS15 crossed by the double A at the "Vault" cue. ME3's Earth prologue:
  no button prompts either. The log says `hints: the game asked whether its hints are on (...): answered off`.

### Frame pacing and the recenter on the sequels (lane BETA2, 2026-11-27; research/22 "Frame pacing on the sequels", T10, T43)
- [ ] The Quest 3 over Link (and over Virtual Desktop), ME2 and ME3, fpsVR on: load a save, walk, then a second load (a door
      or a level change). Does the headset stay at its full rate after each load, or drop to half and stay there? If it drops,
      does it come back within about 15 s by itself? The game's log then has `quest pacing: entering Stuck`, `recovering try`
      and `recovered after` (or `gave up`) lines: send them with the fpsVR session. ME1's fix for the same report (2026-11-07).
- [ ] Double-click the right stick (two quick clicks) on foot, on the 3D screen in a conversation and in a menu, ME2 and ME3:
      the view recenters (ME1's gesture; the menu button isn't needed any more). Does a single click or the power wheel's hold
      still do only what it did? In a conversation or a menu, does the game react to the two clicks too (ME3's area map)?

### B4, the sequels' performance at their heavy places (lane BETA11, 2026-11-28; research/94, T07, T08, T10, T17)
The fake headset ran at 30 fps with the GPU at 705 MHz all day, so only a headset says what a streamed Quest does at 72-120 Hz.
fpsVR on in each; Display stays Balanced unless a line says otherwise. Send each fpsVR session (`tools/fpsvr-session.py`
reads them) and the game's `Logs\LE2MEVR.log` / `LE3MEVR.log`.
- [ ] ME2, Lazarus's catwalk (`lazarus-65-catwalk.pcsav`, the beta-fixtures README's slot) and Freedom's Progress's spaceport
      (Save 4): stand, turn a full circle twice, walk 30 s. Note fpsVR's CPU and GPU frame times and the share of reprojected
      frames; then our menu's Diagnostics > "Measure frame timing" once at each (its `perf\*-frames.csv` is the comparison).
- [ ] The same two places with `[Performance] earlyFrameWait = 1` in `%LOCALAPPDATA%\MEVR\settings.ini` (the game takes it
      within a second; put `auto` back after): on the fake headset it halved the render thread (Lazarus 9.8 -> 5.2 ms). Does
      fpsVR's CPU frame time drop, and does the Quest stay at full rate after a load (the half-rate drop ME1 saw with the early
      wait on a Quest, 2026-11-07)? This answers the owner's question on the sequels' early wait for a streamed Quest.
- [ ] ME3, the CIC (Save 31) facing the galaxy map's side, Firebase Dagger's fight if a save reaches it, and Earth's prologue
      once its gameplay starts (a new career): the same two captures. Earth was the worst place measured (31.6 ms of render
      thread a frame with the late wait at 30 fps, 7.3 with the early one).
- [ ] ME2, Display's Performance mode against Balanced at the catwalk: fpsVR's GPU frame time (the size moved the GPU 18% each
      way here; the render thread hardly).

### ME3's double A at cover (lane BETA7, 2026-11-27; research/81 section 9.8, T33)
- [ ] On by default since lane BETA8's run (research/81 section 9.9; `mevr traversal gestures off` for a session, `[Traversal]
      commit = 0` the setting's off). ME3's prologue
      (the climb-up tutorial with Anderson, `BioD_ProEar_200`), Mars and Menae: walk up to a low wall or a ledge and double-tap
      A. Does the "Vault" / "Climb up" label stand on the cover's top only where it acts? From a step or two away, does Shepard
      walk to it by himself first, and does your own stick take over at once? Is the vault's and the climb's view comfortable
      (`[Traversal] view`, `mask` as on ME2)? Next to a ladder the double A does nothing (the grip climbs it). With the gun held
      in the right grip, or both hands on it, does the double A vault and climb as on ME2 (the owner's answer of 2026-11-27)?
- [ ] The places lane BETA8's script couldn't reach (research/81 section 9.9; the default stays on meanwhile, the owner
      2026-11-28): Mars' gondola once the cable car has docked (does the double A vault there, or does the car's own script
      move you?), and Menae past the 500 gate (eight climb-ups: `600WalkA` four, `700WalkB` two, `800SouthCamp` two).

### One traversal system: ME3's ladders, ME1's mount and fall (lane TRV3, 2026-11-26; research/81 section 8, T57)
- [ ] ME3 ladders (`[Traversal] climb = dip`, the default): walk up to a ladder (Firebase Dagger by `me3-combat.ps1`, or Mars'
      exterior walk, the prologue on Earth). Does the "Grip ladder" label stand on the ladder's face? Reach out: a light tick when
      your hand comes onto the ladder, the drawn hand stopping on a side rail (bars are guessed, so only the rails stop it);
      close the grip on a bar or a side (2026-12-03: a bar didn't take before, only the sides): a click, then a dip of about
      half a second, standing at the top. Is that natural and comfortable? Does walking into the ladder do nothing (no accidental
      climb)? From the top: grab the ladder's head, and the rails just above the landing at waist height (the owner's "Both"):
      both should take you down. Seated and with one hand only too.
- [ ] The same with `mevr traversal climb ride` (the game's climb at its pace, the body riding it) and `paced` (hand over hand:
      the climb follows your pull, hangs when you stop, rides on after 8 s): which feels right? The paced hand isn't pinned to its
      rung yet: does it slide?
- [ ] A refusal (a squadmate or an enemy at the ladder's foot): two short buzzes, nothing else.
- [ ] ME1's mount and fall (Feros, an uncharted world's base, the finale's climb): near a ledge the "Climb up" label at the ledge
      (or "Drop down" ahead); A climbs as before: does the view stay steady and the body under you through the climb? The log's
      `traversal LE1: the game's mount up in ... s: ... m up` says what the move did (not yet seen in a game).

### ME3's fist: the instant strike and the hand's look (2026-12-03; research/le3-melee-audit.md "The instant strike")
- [ ] ME3 in a fight, the gun put away, a trooper within about 2 m ahead: close the right fist (grip and trigger). A Soldier,
      Engineer, Infiltrator or Sentinel sees an orange omni-blade come out of the back of the forearm past the fist; an Adept or
      Vanguard sees the biotic glow on the right hand. Punch: the trooper is hit as the fist lands, with no lunge, no swing of
      Shepard's body and no jump of the view; the blade or the glow flares. Open the hand: the look goes back in.
- [ ] The same with the left hand's Biotics focus (left trigger) held at once: both hands show their own look.
- [ ] The gun drawn, a trooper within about 2 m: swing either hand (trigger released). The trooper is hit as the swing lands,
      with no lunge and no gun-butt animation; several quick swings each hit (the cooldown permitting).
- [ ] A Soldier (then an Engineer, Infiltrator or Sentinel), the gun away: closing the right fist sounds the omni-tool arming at
      the hand (the Soldier; the others may have none: the log says which were loaded), a punch sounds the class's own blade
      swing, opening the hand the omni-tool closing. Say whether they sound right and come from the hand.
- [ ] Every landed strike (fist or gun) gives one heavy, low thump in the striking hand at the moment of the stroke; a swing with
      no enemy in reach only the short light tick. Say whether the thump's strength and length feel right.

### ME3's melee and hit cameras in first person; the sequels run on without focus (lane BETA13, 2026-11-28; research/95)
- [ ] ME3 in a fight, the gun in the right hand: strike a trooper within reach with the open left hand. The view stays at your
      eyes through the strike (it used to jump a metre and a half behind Shepard for half a second); no flash of the view
      ahead or behind as the strike starts and ends. The same with the gun put away and the right fist (the omni-blade).
- [ ] ME3, a knockback or a blow taken (a Brute's or a Centurion's, a shotgun at close range): the body hides under the dip as
      before, and the view stays at your eyes (it sat behind the hidden body for a second or two). The view slides with Shepard
      as he is knocked back (kept: the owner, 2026-11-28); say if it isn't comfortable.
- [ ] ME3 with `[Hands] noCover = 0` (the game's cover snapping): A next to cover keeps the view first person through the cover
      entry (not reached by script).
- [ ] ME2 and ME3: take the headset off or open the dashboard mid-fight, or alt-tab on the desktop: the enemies keep moving
      and shooting, as in ME1. `[Game] pauseUnfocused = 1` brings the game's own pause back.
- [ ] Thespian mode on ME2 and ME3 (experimental: the menu's Voice page > Thespian mode): read a reply aloud. Shepard's own
      recording of that line stops at once (at most its first syllable) and the other person answers; the same reply taken by
      the stick plays Shepard's line in full. ME3's spoken pick was never run by script (the fake headset has no input focus).

### No flinch when hit (lane HIT1, 2026-11-26; research/92)
- [ ] In a firefight on ME1, ME2 and ME3, stand in the open with the weapon raised to the eye (a red dot or a scope) and get
      shot: does the body, the gun and the view stay still at each hit, the sight on the eye, with a short buzz in both hands?
      ME2: the shields breaking was the old flinch's strongest. Knockbacks still dip and hide the body. A/B:
      `mevr flinch game` / `mevr flinch refuse`; `mevr flinch status` counts; a log `hit reaction: ... got through anyway` is a
      missed path. ME1 is unmeasured.
- [ ] Staggers refused too (2026-12-01, research/92 section 5): on ME2's Freedom's Progress, a Vanguard's Biotic Charge (fist
      push) into a sabotaged mech that blows up next to you: do you stay where you landed, the body and hands still yours, with a
      short buzz, instead of being carried about a metre back with the body gone? The log: `a stagger (refused in VR first person
      with the flinches)`, no `knockdown:` line.

### ME3's wrist tap (lane OMN1, 2026-11-26; research/57 section 10)
- [ ] On foot with the weapon holstered, raise the left wrist: the target (a small ring) sits on Shepard's drawn left forearm,
      not at your controller. Tap it with Shepard's right index fingertip: the rail opens on the wrist; tap again: it closes.
      The log's `omni-tool rail: the tap's target is on Shepard's drawn forearm, the fingertip his` and `a reach for the wrist
      target (#n): closest x cm ... tapped`; a miss says how close it came and why. With a gun drawn the tap is refused (as ME2).
- [ ] The controller's menu button (the Mission Computer), then Save or Load from it: the screen stands on the wrist with the
      Normandy around you in stereo, no flat copy of the menu in front (Halcyon's log `[PRESENTATION] submit=GAMEPLAY_STEREO`
      after at most a tenth of a second of `CINEMATIC_MONO`). The rail sliding out beside the screen is ME1's and ME2's design.
- [ ] Touch the rail's entries with the drawn fingertip (Journal, Map): the page opens on the wrist.
- [ ] ME3's pause menu on the omni-tool (your report of 2026-12-16: the hands froze): open it, move both hands. Shepard's arms,
      the omni-tool and the screen follow the left wrist, and the right index fingertip presses Journal and Squad. Also the
      weapon and power wheels: the hands go on moving while the game is paused. Log `paused body:`.

### ME3's Atlas on your hands (T35, 2026-12-23; docs/systems/mako.md "ME3's Atlas")
- [ ] In Grissom Academy's dock bay (the mission save `BioP_OmgJck` 1600) walk to the empty Atlas and press A. Raise both hands:
      the cannon follows your right hand and the claw your left, where you feel them. Too heavy or too light: `mevr atlas lag 0.04`
      to `0.15`; too near or far: `mevr atlas scale 1.8` to `2.6`.
- [ ] Point and fire (right trigger), then the rocket (left trigger): both land on the ring, up and down too. Close the claw with the left grip.
- [ ] Swing the left hand hard: the claw smashes, and only on a real swing. B still smashes. Say if the smash moves your view.

### ME3's Reaper on Rannoch, the targeting laser (T35, 2026-12-23; docs/systems/weapons.md "ME3's targeting laser")
- [ ] The mission save `BioP_Gth002` 12 (or play Priority: Rannoch to its end). Point the laser at the red eye and hold the
      trigger: does the beam run from the gun to where you point, in both eyes, and is the red eye easy to hold at that distance?
- [ ] Dodge: at each of the Reaper's beams step aside with the stick, stop, paint again. Fair, too easy or too hard?
      `mevr laser easier off` is the flat game's; `[TargetLaser] coreScale` (1.5) and `turnScale` (0.7) are the two numbers.
- [ ] Open your grip mid-fight: the laser stays in your hand.
- [ ] The ground shaking and the slow motion at the end: comfortable?

### ME3's mounted guns (lane T35, 2026-11-25; research/le3-mounted-guns.md)
- [ ] Drift (research/le3-mounted-guns.md section 16; none on the fake headset): at the Rannoch N7 tower gun hold both handles
      still for a minute, look around and lean, sweep the gun left and right a few times and come back to where you started, let
      go of one hand and take it again: does the gun ever creep, or end up pointing elsewhere with your hands back where they were?
- [ ] The hands on the handles and A (on by default, lane T35HANDS; research/le3-mounted-guns.md section 14): at the Rannoch N7
      tower gun walk up and grip both handles: your hands glide onto the handles in a quarter second and close round them, thumbs
      up (is that the handle's real shape, `[MountedGun] handleAxis = x`, or should it be `z`?); swing the gun: it turns with your
      hands and they stay on the handles even with the controllers a little off; let go: they glide back to your controllers. Is the
      glide (`handleBlendS` 0.25) right? Then press A standing within arm's reach: the gun is yours where you stand, no walk; from two
      steps back: a buzz, nothing moves (is 0.9 m, `useReachM`, the right reach? does the refusal need a visible hint?).
- [ ] The body never leaves (on by default, lane T35BODY; research/le3-mounted-guns.md section 13): at the Rannoch N7 tower gun
      (`mounted-gun.ps1 -Gun static -NoEnter`) walk up and grip both handles: your arms stay on the grips, look down: your body
      is where it was, nothing jumps or plays an animation as the gun becomes yours; swing and fire; let go of both: one thump, the
      turret shuts down, you are on foot where you stand, no animation, the view never moves. Does the right hand's rifle vanishing
      while manned (the game hides it) feel wrong? (The owner answered 2026-11-25: the rifle hidden is fine, the thump is the cue,
      A never walks: section 14.)
- [ ] Walk up and grip (on by default, lane T35GRIP; research/le3-mounted-guns.md section 12): at the Rannoch N7 tower gun
      (`mounted-gun.ps1 -Gun static -NoEnter`: Shepard on foot behind it) walk to the gun, a tick as each hand reaches a grip,
      squeeze both: the gun is yours at once and the view does not move at all (no fade, no jump, no seat), swing and fire it;
      let go of both: after half a second you are on foot where you stand, the view again without a jump (about a second of the
      game's exit runs first). Is letting go to leave right, or should only the stick leave (`releaseLeaves = 0`)? Is it
      acceptable that nothing of Shepard is drawn while manned (option A2: arms on the grips)? Does a grab with a gun drawn work?
- [ ] First person at the gun (on by default, lane T35FP; research/le3-mounted-guns.md section 8): at the Rannoch N7 tower gun
      (`mounted-gun.ps1 -Gun static`) the view stands behind the gun at your own height, facing it, Shepard not drawn; reach for the
      two grips (a tick when a hand is at one), squeeze: both taken (a click); swing the gun by moving the hands (left: the muzzle
      right; down: the muzzle up), it stops at the game's limits, it feels heavy but not laggy (`slewDegS`); either trigger on a
      grip fires along the barrel, the ring where the barrel points, a pulse per shot; let go: the gun stays. Is the place right
      (the grips at a natural reach, `grabRadiusM`)? Is the missing body/hands acceptable (option A)?
- [ ] On the shuttle gun (`-Gun shuttle -NoOpen`) and the Priority: Rannoch chase (section 8.4): the view rides the base without
      sickness; with `mevr mountgun vignette on`, is the vignette wanted there (option G)?
- [ ] ME3's comfort vignette on foot (`[Comfort] vignette = 1`, fixed: section 9): drawn while turning or walking.
- [ ] Reach the Rannoch N7 tower gun with `tools/le2-halcyon-run/mounted-gun.ps1` (no save needed). As shipped: the game's own
      `( )` crosshair is visible on the HUD over Shepard's shoulder (it was hidden with nothing in its place), the right stick
      aims, the trigger fires, X reloads, the left stick pulled back leaves the gun. Is the third-person view behind Shepard
      bearable in the headset?
- [ ] The prototype, `mevr mountgun hand on` (or `[MountedGun] handAim = 1`): the ring where the right hand points, the gun
      turning to it while the view stays still, shots landing at the ring. Better than the stick? (research/90 question 1.)
- [ ] `[MountedGun] vignette = 1` with `[Comfort] vignette = 1` on the Rannoch N7 shuttle gun (`-Gun shuttle -NoOpen`): ME3 drew
      no vignette at all on the fake headset (on foot either); check whether it draws in the headset before judging it.

### The clouds, the line and the drop; the formation (lane FPC9, 2026-11-22; research/69 item 46)
- [ ] ME1, the comm room's transmission after Anderson's briefing (first person on): you stay in the comm room, never in the
      sky. It is filmed in the room (lane CUT1, research/85 section 2), so it plays in first person: the Eden Prime footage on
      the room's own screens, Anderson and Nihlus beside you, no second Shepard standing in the room, no pause; say whether that
      is the right way to see it (or the 3D screen).
- [ ] ME1, Ashley's introduction on Eden Prime: the cutscene of her fight never takes you into the sky; in her conversation
      after the geth fall, Kaidan and Jenkins walk to places round you and Ashley (a square), nobody standing behind you or in
      front of her.
- [ ] ME1, the drop: the landing bay opens with you next to Anderson, Kaidan and Jenkins by the Mako, the group standing round
      you and Anderson; Nihlus on the raised deck walks off to the ramp. Is this "the same loading deck", or should the whole
      group stand on the raised deck?
- [ ] Any conversation with three or more people (all three games): nobody stands in a line with you or behind another from
      your view; people standing nearby only move when they would be in a line.
### Cutscenes by kind; the footage at half rate (lane CUT1, 2026-11-22; research/85)
- [ ] Any game, a cutscene that shows somewhere far away on the 3D screen (ME1: the drop's flyby after the landing bay, a
      planet's flyby, the Normandy's escape from the Citadel): the picture changes at half the game's rate, like a transmission,
      while the screen and the room around it stay smooth when you turn your head; the rest of the screen's content (a
      conversation, the parts of a cutscene filmed where you are) at the full rate. Say whether half rate is better for
      immersion than full (`[Cinematics] remoteRate = full` to compare).
- [ ] ME1, the comm room's transmission with first person on: it is filmed in the comm room (the Eden Prime footage is video on
      the room's screens), so it can be watched in place. Say whether you prefer it in first person in the room or on the 3D
      screen (research/85 "Questions").

### Clusters round the speakers; authored formations kept (lane FPC10, 2026-11-22; research/69 item 48)
- [ ] ME1, the drop (the landing bay, five speakers): the group by the Mako with Anderson addressing it as the game stages it; nobody
      steps between you and whoever speaks. Does the shape feel like people gathered round a briefing?
- [ ] Any conversation with four or more people: whoever has the most to say stands across from you; your squad, when it has
      nothing to say, stands a little behind the gaps, never between you and a speaker. Natural, or too tidy?
- [ ] ME1, Kirrahe's speech and the Council: nothing moves (as before).
- [ ] ME2, Tali's reintroduction: her quarians keep facing you (guns as the scene draws them) and never walk into the group.
### First-person conversations and moments on ME2 and ME3 (lane FPC2, 2026-11-20; research/le2-conversations-in-world.md section 6)
- [ ] ME2, Freedom's Progress, Tali's reintroduction with Comfort > Conversations > First person: open the door, the cutscene
      plays around you in first person (you stay where you stood; the cutscene's Shepard isn't drawn where you are), a dip from
      black as it ends and the conversation begins with Tali in front of you. Say whether being left where you stood while the
      scene walks on feels right, and whether the dip is welcome.
- [ ] The same conversation: your eyes where first person had them on foot and at your own height over Shepard's floor
      (lane FPC3, section 7.1; the "shoulders" a snapshot showed were Shepard's hands, held up by the test's replay): look down
      at your body and at the speaker's eye level (a tall or short player should feel their own height).
- [ ] ME2 or ME3, a conversation on a lift or in a shuttle (ME3's Tuchanka shuttle `kro002_shuttle_ride_in_m_dlg`): you ride
      with it, never left behind or pulled off the floor (section 7.2).
- [ ] A floor marker (a thin pale ring on the floor) where a scripted walk you follow ends: small and quiet enough? On ME1's
      walk with Anderson to the council it shows where his walk ends and fades once you stand in it.
- [ ] ME3: a conversation the presence table sends to the 3D screen (the docking officer at the Citadel's arrival) does go there.
- [ ] ME2 and ME3 (lane FPC4, section 9): step or lean half a metre away from where you stood in a first-person conversation:
      the person speaking keeps looking at your eyes, not at the spot your body left (the eyes stand-in).
- [ ] ME3, a first-person conversation opened where you stand (Khalisah at the embassies): your eyes at once where they were
      on foot (no rise of 30 cm after the opening), the body under you.
- [ ] ME2 or ME3, a conversation that seats Shepard: your view sits down with him and comes up again when he stands; the stick
      doesn't walk while seated (section 9.4).
- [ ] ME3, a cutscene that walks Shepard with someone beside him: fall 3 m behind and the scene waits for you, then goes on
      when you catch up (section 9.4; not seen in the game yet).
- [ ] ME2 and ME3: at a first-person conversation's end you keep looking where you looked (no turn of the view to Shepard's
      own facing; ME3's Prothean moment at the embassies is where it was seen, section 9.6).
- [ ] ME2 and ME3 (lane FPC5, section 10.1): someone who speaks to you from farther than 3.5 m walks up into a loose circle
      around you before their line, at a walking pace, and turns to the circle's middle; the one you came to talk to stays put;
      someone seated or a hub character of ME3 stays where they are. Say whether the walk-up feels organic.
- [ ] ME2 (section 10.1): your squad gathers beside you, a little behind, at a conversation's start, and stays there through it
      (no drift back toward where Shepard's body stood).
- [ ] ME3 with the game's subtitles on (lane FPC6, section 12.1): a long line under the speaker is whole (no word left on the
      panel below), and a conversation that opens somewhere else puts you at Shepard's head there, not behind him (12.2).
- [ ] ME3, Purgatory's drink: your head drives Shepard's (lane FPC7, section 13; the owner's choice "Your head drives him"): use
      the bar to drink; his body stays under you in first person with the glass in his hand at the bar (no back or head in front
      of your eyes), leaning over the bar leans him with you, and nothing jumps or blinks. Say whether his arms reaching for the
      animation's glass look right, and whether his body ever vanishes (the fallback, when it can't reach).
      Since lane NAS1 (research/76 section 8, the owner's rule: no authored Shepard in first person) his arms are your controllers'
      whenever the drink plays without the scene action (FPC8's arms that brought the glass to the mouth are gone), his legs stand
      under you, and his body stays under you however far the drink leans him. The same on ME2 at Kasumi's bar (the Normandy's
      observation lounge): from the drink's first frame you are in his body, never behind his back.
- [ ] Every game, first person (lane NAS1, research/76 section 8): standing near someone the game has Shepard look at (a
      conversation's speaker, a squadmate), his chest and shoulders under your arms stay with your body instead of turning toward
      them. ME2 and ME3, looking down at your legs: pushing the stick and letting it go shows no start or stop step (the run's legs
      at once, then the idle's still legs). ME1, first person in scenes on, the Spectre walk or Liara's intro: once the view is back
      with Shepard after the walk, his legs stand under you instead of walking in place.
- [ ] Every game, on foot (lane NAS3, research/76 section 10.2): get knocked down in a fight (ME1: an enemy's Lift or Throw on
      you; ME2: a krogan's charge or a heavy melee; ME3: a Brute's charge, a Banshee's or Phantom's grab, a shockwave). A short
      fade to black, both controllers buzz, and your body is gone while the game's view tumbles; once Shepard is up, a second short
      fade and the body is back. Say whether the fades feel right (each about half a second) and whether the moment the body
      comes back is too early or late. ME3: A with the stick sideways never rolls you (the game's roll is off in VR).
- [ ] First person in scenes on (lane NAS3, research/76 section 10.1): ME3's Khalisah interview in the embassies (she is punched
      in it) and ME2's Kasumi bar's two failed pours open on the 3D screen at once, never in first person.
- [ ] ME3, Purgatory's drink: **you pick up the glass and drink it yourself, and the scene ends at once** (lanes ACT1 and ACT2,
      research/75; first person in scenes on): use the bar; the scene waits with the glass standing on the bar's front edge (about
      a metre from your eyes: step up to it) and your own arms on the controllers. Reach for the glass (a light tick when your hand
      is close), squeeze the grip (a click), bring it to your lips tipped toward you and hold it about half a second (a pulse),
      then lower it onto the bar and let go: the scene ends at once, the glass stays where you put it, Shepard plays none of his
      drinking animation. Say: is the glass easy to find and reach (reachM 0.50 m, grabM 0.10 m), does it sit right in the hand,
      does the sip trigger naturally (mouthM 0.12 m, tilt 15 degrees, holdS 0.4 s), does the end feel instant (no frame of his
      animation, no jump of the glass). B, or 20 s without a grab, ends the scene at once too (the game counts that drink). On the
      third or fourth drink in a row the screen goes black and you wake with Shepard in the booth (the view goes with him).
- [ ] ME2, Kasumi's bar (lane ACT2, research/75 section 10): the same drink; there the glass stays where it stands (2 m away: no
      surface was traced) and the scene's first frame leans Shepard over the bar (his back in view). Say how far that is from playable.
- [ ] ME1, any first-person conversation or scripted walk (research/69 item 45): Shepard's body stays under you while the scene
      animates him (no head or back in front of your eyes); a scene that bends him far shows no body rather than his back.
- [ ] ME2 and ME3 (section 10.2): the speaker's line under their face (legible, not inside their body) and the dialogue wheel in
      front of you where it opens (reachable by eye without turning; the replies' whole text on it).
- [ ] ME1 (section 10.4): after a conversation that faced you to the person you came to talk to (or that you turned in with the
      right stick), the view on foot keeps that facing (no turn at the conversation's end).

### ME2's first-person audit and start positions (lane AUD2, 2026-11-28; research/96, T49)

Claude checks the rest on the fake headset (`tools/sequel-conversation-audit.ps1`); these need the owner's headset.
- [ ] ME2, Lazarus, Miranda's first meeting (A at the door-like panel after the mechs) with First person on: from where you pressed
      A, can you see Miranda and Wilson's scene, and if you stood back in the corridor, does the scene's door read as one you can
      walk through? Say where you pressed A from (the fake headset's run pressed it 1.6 m away: the scene plays in the open doorway).
- [ ] The same pressed from 3 m back, by default since the owner's answer of 2026-11-28 (`[Cinematics] worldStartPlace = scene`;
      `player` is the other value): a pale ring on the floor at Shepard's place in the doorway and the walking area around it; walk
      there with the stick (the wheel down). Does it feel like walking into the scene, and is the ring wanted?
- [ ] ME2, any first-person conversation: push the stick into a wall or a closed door (the wheel down): you stop at it and never
      see through it (ME1's walk guard on the sequels, research/97, with closed doors since research/96; `mevr convo walkguard
      doors off` is the line that missed doors).
- [ ] ME2, Miranda's first meeting from a few steps back (lane CIRC1, research/96 section 6): Jacob and Wilson walk round you into
      the circle and never stop in your face or between you and Miranda; when one stops short and walks on to its place or steps
      aside, does the second little walk look natural (it sets off after a beat), or like a fidget? (`mevr convo circle clear off`
      is the old way, for an A/B.)
- [ ] ME2, Freedom's Progress, Tali's reintroduction and the conversation after it (lane FIX2, research/96 section 7): the quarian
      guards stay in the row the scene stands them in, and Jacob and Miranda stay where the cutscene leaves them (nobody walks into
      a circle round you). Does the group read as the scene's own, or does someone stand where you can't see Tali or Prazza when they
      speak? (`mevr convo circle authored off` is the old way, where they walked into an oval.)
- [ ] ME2, the Illusive Man's call after Freedom's Progress (`profre_illusive_d`): it plays on the 3D screen now (it was held in
      first person facing a figure 284 m away). Is the screen right for it?
- [ ] ME2, Jacob on Lazarus (the first talk on the catwalk, `procer_leading_intro_d`, and the tech-powers talk with Wilson,
      `procer_techpwrs_tutor_a`) in first person (lane POSE1, research/le2-conversations-in-world.md section 21): at each camera cut
      and each new line, does Jacob move continuously (a pose blending in within about half a second, a new facing as a turn at a
      natural pace), with no snap and no "walking backward and back"? Do his gestures and lip sync still play as the scene has them,
      and does anyone now look sluggish or drift? Then once with `mevr convo poseblend off` and `mevr convo facing off` (the old
      snaps) to compare. If anything looked off, report a bug from the menu right away: it now carries the scene's trail.
- [ ] ME2 or ME3, any first-person conversation (lane CENSUS1, research/103; nothing to look at in the headset): after the scene
      ends, `%LOCALAPPDATA%\MEVR\scene-trails\` holds a file named for the time and the scene (the owner's machine keeps them:
      `[Report] mode = local`), and the mod's log says `kept in the ring as ... (N absorbed events)`. Claude then runs
      `python -I tools/pose-census.py calibrate --census <facts>` on it (the census's sizes against what the layer absorbed). Claude
      can check the file's shape alone on the fake headset.
- [ ] ME2, Miranda's first meeting on Lazarus and the Jack-Miranda argument on the Normandy (`norcvc_conflict_h`), in first person
      (lane STAGE1, stage once, research/le2-conversations-in-world.md section 22): does everyone keep one place for the whole talk
      (Wilson no longer shuffles between marks, Jacob no longer turns toward a spot he never reaches), and does anyone the scene
      really sends across the room walk there (or go while you look away), never through you? Walk a few steps during the talk:
      do people still face you sensibly? Then once with `mevr convo stageonce off` to compare. Watch Jacob in Miranda's scene: the
      stage re-asserts his facing often; does he fidget? Its keys (`worldStageOnce`, `worldStageOnceSimilarM` 2,
      `worldStageOnceMarginM` 1.5, `worldStageOnceSpaceMinM` 2, `worldStageOnceTargetDeg` 30) wait for the owner's yes.
- [ ] **Walk-ins** (all three games, 2026-12-03, research/110; session "First person dialogue fine-tuning"): nobody walks on the
      spot any more. ME2, Miranda's first meeting on Lazarus (`procer_vixen_intro_d`): when the scene begins on its second start
      (E4), Miranda's 6.4 m walk-in is carried to her mark (not yet seen in the game: the runs began on E0); does it read as her
      walking over (the feet sliding? the pace right, or would a jog read better?), and does she end where and facing as the scene
      has her? Jacob's 2.5 m walk-in to a mark 6 m off stands: does a person held still while the line starts read naturally?
      ME1, Ashley's culmination (`NOR10_09ashley_DS2`): her walk can't be made (a mesh in the way), so she is put by Shepard once
      you look away; keep her in view and she stays at the door until you do. Does that read right, or should she take another
      way? Compare once with `mevr convo walkin lock` (the old legs on the spot). Claude checks arrivals alone on the fake
      headset (`OFF ITS MARK` lines, the `walk-ins:` end line's seconds on the spot).

### One settings file for the three games (lane SET, 2026-11-18; research/25 section 20)

Claude can check the first three alone on the fake headset (section 7's runs; back up `%LOCALAPPDATA%\MEVR` first, or use
`tools/fake-headset-session.ps1`, which puts settings.ini back).
- [ ] The first launch after the update (any game): `settings:` lines in its log say `LE1MEVR.ini is the base`, `LE2MEVR.ini
  taken`, each value ME2 keeps for itself, and `marked [Settings] shared = 1`; `%LOCALAPPDATA%\MEVR\settings.ini` opens with its
  header comment; ME1 plays as before (every setting the same: the stance, the sights, the comfort rows).
- [ ] A row changed in ME2's menu (the physical crouch, the owner's example) is the same row's value in ME1's and ME3's menus at
  their next start; a performance row (Display > Performance) stays each game's own.
- [ ] A key edited by hand in `ASI\LE1MEVR.ini` while the game runs reaches ME1 within a few seconds (`settings: [X] k = v in
  LE1MEVR.ini: ME1's own`) and not ME2.
- [ ] The owner: share the seven values ME2 kept (docs/trilogy-plan.md "Asked 2026-11-18, night"), or leave each to a menu change.

### The sequels' render size from the headset (lane AU4, 2026-11-18; research/le3-flares-and-window.md section 6)

- [ ] ME2 and ME3 after a first VR start on the PS VR2: the second launch renders ME3 at 2400x2448 and ME2 at 4352x2448 (16:9,
  its HUD isn't drawn narrower); both sharp and smooth, ME2's HUD, menus, wheel and room screens whole. (ME2's 16:9 against
  4:3 was settled on the fake headset by lane AU9: 16:9; research/le3-flares-and-window.md section 6.1.)

### Tonight's fixes and ME2's hacking games (2026-11-18, session "VR mod for Mass Effect Legendary Edition")

- [ ] Squad moves only by the B arc (b3b7f95a, every game): in a fight on ME1, ME2 and ME3, squeeze and release the left grip
  anywhere away from the gun while pointing at the ground: nobody moves. Then place the squad with the right hand's B arc
  and call them back with a double B: they go and come back. The log has no `squad orders: let go on the ground` lines any
  more.
- [ ] ME2's bypass and hacking minigames by the right fingertip on the left-wrist screen (the owner's choice, 2026-11-18; not
  fixed yet: this run diagnoses it). Freedom's Progress has a bypass panel at the Vorcha (`BioD_ProFre_200Vorcha`
  `SFXPointOfInterest_0`). Open it, then: hover the right index fingertip over a node without touching (does the node reveal
  its symbol, and does it reveal the node under the fingertip or one beside it?), press a node (does it select?), and try the
  right controller's ray and trigger the same way. Note how far off the highlight is from the fingertip, in which direction,
  and how late it follows. Take a snapshot (both sticks tapped) with the fingertip on a node. Do the same at a hacking
  (decryption) panel if one is near. What Claude reads afterwards: the log's `game pointer:` lines (the screen's size at
  opening read 0.42 x 0.00 m on 2026-11-18, then 1,174 mouse moves at the window's right edge and 0 clicks), whether any
  `gui cursor:` line appears (the game's own mouse route; none on 2026-11-18, only window messages), and the snapshot's
  `gamePointer` and `mod.guiCursor`.

### The sequels' eye distance, an A/B (lane AU9, 2026-11-18; research/38 "The sequels' eye distance, an A/B")

The owner: "Need to validate in headset, whatever gets us closest to feeling like we are attached to the body." Today's eye
sits 24-34 units (cm) ahead of Shepard's head bone on ME2 and ME3; ME1's about 4. One session, both games, no file to edit:
- [ ] On ME2 (any on-foot save) and then ME3, recenter standing straight, open our menu (both sticks held), Advanced >
  Tracking > Eye position (headset test), and try each of **Today**, **Between** and **At the face** (it applies within a
  second; close the menu after each pick). At each: look straight down at the chest and the belt (the body should be under you,
  not behind you), hold both hands out and bring them to the face (the drawn hands should meet the real ones without the arms
  looking short or bent back), walk forward and turn your head left and right (no body or shoulder in front of the eyes, no
  neck or collar in view), draw a gun and raise it to the eye. Note which feels most attached to the body, per game, and
  anything that pokes into the view (the collar, the hood, hair) at Between or At the face.
- [ ] Say which one becomes the default per game (today's stays until then). The log line `constant eye: the first-person eye
  ...` names the one in use; `arm IK: first person camera vs Shepard's head bone: forward N` the distance (fake headset: ME2
  29 today, 18 Between, 4 At the face; ME3 29-32, 17-20, about 3).

### Walking and crouching on ME2 (lane M2W, 2026-11-18; research/38 "ME2's late start", research/23 section 8)

- [ ] ME2, weapon away: push the stick the way Shepard faces, then the opposite way, a few times. Shepard runs at once both
  ways (before: about 0.3 s late after a turn), and stops at once when you let go.
- [ ] ME2: crouch for real with the weapon away, then walk a step: he stands to walk (ME2 has no crouched walk exploring) and
  crouches again when you stop while you stay down; with a weapon drawn he walks crouched. Stand up: he stands. Log
  `posture: the game stood Shepard up while you are crouched`.
- [ ] ME2 and ME3: tap the left stick click on foot: Shepard crouches, tap again: he stands; no area map and no objective
  radar. Both stick clicks held still open our menu.
- [ ] Reach toward a squadmate (ME2, then ME1; `[Hands] crouchMinDropM = 0.25` and `crouchLeanRatio = 1.0`, the defaults
  since 2026-11-18): no crouch, and the log's `posture: a lean, not a crouch`; a real crouch still crouches.
- [ ] Walk backwards with the weapon away (question 19): today the legs run sideways; say which option to build.

### The crouch and the run, the body under you (lane ANC, 2026-11-18; research/29 "The crouch that went third person", "A run never lowers the body")

- [ ] ME2 (then ME1): crouch for real behind a barrier until Shepard crouches, peek over it, stay a few seconds, stand up.
  What you should feel: the body stays under you the whole time, no click toward the barrier and back (the owner's "almost
  magnetic" pull), the hands on the controllers. The log has no `arm IK: body anchor: third person` through the crouch; an
  anchor line reads `... (N across: the view's height is your own head's ...)`.
- [ ] The same with the left stick click (the game's crouch while you stand): the body stays under you, your hands with it.
- [ ] Run forward and back a few times standing straight (weapon away, then drawn), and stop: the body never sinks or bends its
  knees (before: 12-18 cm mid-run). The log's `torso: crouching with you: the body down N cm` stays at 3 cm or less while
  running; a real squat still takes the body down with you.

### ME2
- [ ] 2026-12-16, an SMG (any class but the Soldier) and a heavy weapon, ME2 and ME3's heavy weapon: each has a red dot and sits
  in the hand as the assault rifle does after your calibration. Does the dot sit right on the SMG and on the heavy weapon?
- [ ] 2026-12-16, a quick pull of the left trigger on foot (ME2, ME3): the weapon wheel flashes up and goes, no power is cast.
  Held: the wheel stays, as before. With a hand on the foregrip too.
- [ ] 2026-12-16, the menu on ME2 and ME3: Controls > Weapons, Physical melee, Steady view, Draw speed, Comfort's Game screens,
  HUD & sights' Sights and Prompts at the object can be changed, and each change does what it says. ME3: the Voice page too.
- [ ] 2026-11-18 squad weapons, the game's wheel only (research/19 section 13; built offline, not run in the game): on foot with
  Miranda and Jacob, pull the left trigger with your left hand open: ME2's own weapon wheel at your left hand (hold the trigger
  to keep it), never our cards-and-tiles menu; give a squadmate a weapon there and see it in their hands. The same with both
  hands on the gun. ME3 (ME3 section) and ME1 (the hand open: the wheel at once, pointing preselects) likewise.
- [ ] The game's start (T18, research/56 "The sequels", lane FE, seen on the fake headset 2026-11-18): as ME1's line in "The
  game's start": the logos flat, the "PRESS ANY KEY" title and the main menu on the 3D cinema screen at head height, fixed in
  the room with the floor and horizon around it, the scene with depth, the picture still while the head turns; no change of
  view at the key; the load flat from its first frame and no black 3D screen at its end, then the level in VR. The controller's
  ray on the menu moves the game's cursor and the trigger clicks (the front end's screen is the game pointer's now).
- [ ] Stereo (T06; research/sequel-eye-pose-tags.md): both eyes fuse while still and while turning, through menu and
  resume; no doubled or swimming scenery.
- [ ] Life-size stereo (T09; research/30 section 9, lane LS 2026-11-16): the world at its real size and depth (a squadmate
  at arm's length reads at arm's length, a doorway its height, the pistol in the hand not "huge"), far scenery relaxed at
  infinity, leaning forward 1:1, comfortable after ten minutes; each eye now renders its own frustum in a wider window:
  nothing pops in at the outer edge of either eye (a PS VR2's and a Quest's eyes are asymmetric, the fake headset's not),
  and the view reaches each eye's full width.
- [ ] The second eye's speed-up and dynamic shadows on ME2 and ME3 (T08, T11; the owner's yes 2026-11-17, lane DEF:
  `umbraShareResults = 1` on both, `sfrReplayRetry = 0` on ME2, `DynamicShadows` on; research/sequel-render-levers.md "The
  batch before the headset test"): squadmates' shadows under their feet in both eyes, fusing; look past a door frame's or a
  pillar's edge and close each eye in turn: nothing missing in the right eye for a frame as the head moves (the first eye's
  occlusion stands in for the second's); the frame rate holds while a power or weapon wheel is up (the paused world).
- [ ] Floor lock and height (T21; research/le2-renderer-integration.md "What is left of M2"): the eye height standing,
  seated and physically crouched; the calibration's manual height once it is wired.
- [ ] Guided calibration (T27): the whole run with each controller type; the fake headset has no interaction profile, so
  only a headset can show it.
- [ ] One calibration for the trilogy (T27, research/25 section 17, since 2026-11-18): the first launch of any game after the
  update says `calibration: [Calibration.<key>] taken from LE1MEVR.ini` once per controller type (LE1MEVR.log or
  LE2MEVR.log), then ME2 (or ME3) with the same controllers shows "Calibrated <ME1's date>" in Body & calibration, no
  first-run prompt, and the guns sit in the hand as in ME1. A calibration saved in ME2 is ME1's next launch's too. (On the
  fake headset 2026-11-18 with `[Debug] calibrationKey`: ME1 same values before and after, ME2 the same values, no prompt.)
- [ ] Wrist status and the gun's panel (T41; research/41 "ME2's ammo display"): readable on small and large guns, after a
  weapon swap and after an ammo power.
- [ ] Sights (T24; research/le2-vrik.md "The sights on the sequels, mod side"; seen on ME2's fake headset 2026-11-16, LE1 at
  the same pose unchanged): the pistol's dot on the gun's own sight (on the fake headset its ring stood a hand's width left
  of the gun: the eyes take the monitor's shape there), the sniper rifle's eyepiece picture and its pull to the eye, shots
  landing where the dot or the reticle sits. ME3 the same once it has a combat fixture.
- [ ] Comfort and sprint (T30, T32; docs/le2-m6-native-checks.md): snap turns, walking toward the hand, the vignette;
  the sprint as ME1's faster run on all three games since 2026-11-16 (lane GR, research/trilogy-sprint.md; on ME1 it never
  ran before, the game's storm did): A held with the stick forward runs faster with the gun up, no storm posture or camera,
  its speed comfortable, the release back to the run; the same with a weapon drawn.
- [ ] The SMG's body slot (T25; research/le2-vrik.md "A body slot for the SMG", lane WP 2026-11-16, a recommendation):
  with a class that carries an SMG (not the Soldier), reach down in front of the right thigh and squeeze: the SMG comes out;
  let go there and it goes back. Watch for: a hand hanging at your side or on its way to the pistol buzzing in it, a reach
  that feels too low or too far forward. `[Holsters] thighRight` (right, up, forward, radius) moves it.
- [ ] The SMG at the small of the back (T25; research/le2-vrik.md "The SMG at the small of the back", lane SG 2026-11-17, the
  owner's ask; then the owner picks the default): in `ASI\LE2MEVR.ini` (or LE3MEVR.ini) set `[Holsters] smgSlot = lowerBack`,
  with a class that carries an SMG reach behind your back with the right hand, to the small of the back, and squeeze: the SMG
  comes out; let go there and it goes back. Watch for: the draw failing or coming late when the headset loses the controller
  behind you (the log's `holsters: the right controller lost tracking at lowerBack` and `the grab at lowerBack came while the
  controller was untracked`; `[Holsters] lostHandHoldS`, 0.75 s, is how long its last place counts), the controller coming back
  far from where it was lost, the pistol's right-hip buzz on the way round, a reach too high, too low or too far back
  (`[Holsters] lowerBack`); seated, the place beside the chair's back (`seatedLowerBack`). Then thighRight against lowerBack:
  which should be the default.
- [ ] The right stick click and the holsters' refusals (T25; research/le2-vrik.md "The sequels' controls after the review of
  57ae5b4e", lane FX2 2026-11-17; seen on the fake headset): hold the right stick click: the power wheel opens after 0.3 s and
  closes when you let go; a quick tap casts nothing (it used to cast the second mapped power). Since 2026-11-17 (lane CTL,
  the owner's answer to docs/trilogy-plan.md question 14) the click no longer reaches the game on foot: neither the tap nor
  the hold may bring up ME2's area map or objective radar, or ME3's point of interest or area map; the omni-tool's Map entry
  opens the map. On the Normandy or in a hub, a grab at the hip gives the short refusal buzz and no gun (in a fight a let-go
  now holsters: the next line). ME3 the same once it has
  a combat fixture, and there with a heavy weapon in hand (question 13): a grab at any slot gives the refusal buzz and the
  heavy weapon stays in the hand (never thrown away); the game's weapon wheel still switches away from it.
- [ ] ME2's firefights (lane CV2, 2026-11-18; built, not run: the owner was in the headset): (1) in a fight, let go of the gun
  anywhere: it goes back (`holsters: ... goes back in its holster (in combat, where SFXGameModeDefault.TryHolster refuses: its
  own last step ...)`), also mid-reload once the reload ends; does the game draw it again by itself while the fight goes on? (2)
  With the gun holstered, open and close the hand power wheel (X) and the squad's weapon wheel without a pick, and walk into a
  new fight: the gun stays away (`only holsters draw: put back at once`; a flash of it in the hand for a frame or two is the
  known cost), but a power cast from the wheel still casts. (3) Crouch behind a waist-high barrier with drones or mechs
  shooting: do the hits stop (`vr cover: a hit from ... covered ... (by the level look)`), and with your eyes over the top do
  they land? Each judged hit's detail line says the eyes' height and what each look met: send the log either way. (4) Was the
  "magnetic" pull felt while crouching behind cover or while walking up to it standing? `posture: cover watch:` lines, if any,
  name what moved Shepard (research/23 section 7.6).
- [ ] ME2's mandatory vault (lane CV2, 2026-11-18; research/le2-traversal.md "The vault Freedom's Progress requires"; built, not
  run): at Freedom's Progress, the barrier before the warehouse (`CoverLink_5`, where the squad went over), walk up to it, look
  at it and double-tap A, with the gun drawn and again holstered: one vault each time (`traversal: next to CoverLink_5 ... the
  game admits it (...; asked with the head's facing ...; the weapon away: asked as drawn)`). Is it the spot that stopped the
  mission ("at the very beginning ... I'm never able to get into position")?
- [ ] ME1's refused draw (lane CTL, 2026-11-17, the owner's answer to docs/trilogy-plan.md question 15; seen on the fake
  headset): on the Normandy (or anywhere ME1 allows no combat) a grab at the hip gives the short refusal buzz, not the draw's
  click, and nothing comes out; elsewhere the hip grab draws as always.
- The reload by hand (T26): off by default on ME2 and ME3 since 2026-11-16 (the owner: a hand at the hip makes no sense);
  nothing to test until its gesture is redesigned with the owner. The game's own reload button and its automatic reload
  work as always.
- [ ] ME2's faster shield recharge behind cover (T31, research/23 section 7.5): crouched behind a crate with every enemy
  hidden, the shields come back sooner than standing in the open; a flanking enemy in view takes it away.
- [ ] Powers (T44; research/55 "Mass Effect 2"): the push at a hostile, the chest and gun gestures' targets, the coach card.
- [ ] Squad (T45, T46): the weapon menu at the left hand, the placement ring and arc, a hold and a call back.
- [ ] Melee by gesture and B (T34; research/20 "The trilogy's one path", lane MEL 2026-11-17; seen on the fake headset): ME1's
  rules on ME2. With the gun out, a fast stroke of either hand near an enemy (within 2 m) is the game's melee (the pistol whip) and
  hurts it; the right hand with its finger on the trigger fires instead. With the weapon away there is no melee on ME2 (the game's
  melee is the held weapon's, and a holstered Shepard holds none): a fist does nothing there. B never melees on foot any more: holding B
  is squad placement's arc and a double B calls the squad back, and neither swings. Flailing gives at most one strike a second or
  so; aiming, firing and reaching for a holster never strike by themselves. Say whether 2 m and the punch's speed feel right.
- [ ] Voice and Thespian (T47, T48): a real microphone at the ear; the reply panel's place and legibility on the cinema
  screen.
- [ ] Leave on our menu's top bar (T37, question 16; research/28 "Leave", lane LV 2026-11-17; seen on the fake headset at
  `BioP_N7Mine`): finish an assignment, choose to stay on the planet, then open our menu on foot: Leave is there next to Game menu
  and Holster and asks "return to the Normandy?" as B did. Elsewhere (a hub, the Normandy, in combat, in a conversation) it is
  not on the bar. Known: during an unfinished assignment it shows but the game's script answers nothing (plot state 4849).
- [ ] Galaxy projector (T42; docs/galaxy-projector-handoff.md "2026-11-17: ME2's", lane GX2): at the CIC's console press A:
  the map opens as a disc lying on the projector (the CIC around it in stereo, no flat screen), the system's name and the
  Exit prompt on the same disc; look around and lean; the map's depth, legibility, comfort, GPU cost (two captures). The map's
  own controls (the stick, A, Y probes, LB/RB tabs), X back to the room. Not yet: travel, orbit and the scan through it.
- [ ] A streamed Quest (T10): full rate after a load, with no runtime setting changed.
- [ ] The shouldered gun (lane AU8, option B; research/le2-vrik.md "The shouldered gun on the sequels"), ME2 and ME3: both
  hands on a rifle at the shoulder: the view never zooms, the shots group tighter than from the hip (the heartbeat's
  `zoomed shots:` aim error), a melee stroke and (ME3) a roll still work while shouldered; on ME3 a shouldered sniper shot
  hits twice as hard as before.

### ME3
- [ ] 2026-11-18 squad weapons, the game's wheel only (research/19 section 13): the left trigger with the left hand open and with
  both hands on the gun opens ME3's own weapon wheel at the hand (Halcyon's `[WHEELOWNER] LB edge: qualified=1`), never our menu.
- [ ] The game's start (T18, research/56 "The sequels", lane FE, seen on the fake headset 2026-11-18): the title (the Earth from
  orbit) and the main menu on the 3D cinema screen in stereo, at head height and fixed in the room, the start's first second
  flat; the load flat, then the level in VR. Not reached by script: the main menu after "PRESS ANY KEY" (a replayed A didn't pass
  it) and the ray on it.
- [ ] Stereo (T06; research/sequel-eye-pose-tags.md, research/le3-renderer-preview-evidence.md): both eyes fuse while
  still and turning, through menu, recenter and a reload.
- [ ] Life-size stereo (T09; research/30 section 9): as ME2's line; upstream ME3 squeezed everything into the first metre,
  so the scale change is large: check depth and size, and that the HUD panel and sights still sit where they should.
  **Lamps' lens flares and sharpness** (research/le3-flares-and-window.md; the owner's answer to question 17, 2026-11-17,
  lane DEF2: ME3 ships mode 2, each eye's own frustum, `MELE3VR.ini [VR] MetricEyeFrustum = 1`, with the flare fix,
  `ASI\LE3MEVR.ini [Stereo] flareWindow = 1`, at 3072x2216; seen on the fake headset with your PS VR2's eyes replayed): look
  at a ceiling lamp on the Normandy with each eye closed in turn: its flare on the lamp in both eyes, fusing; nothing missing
  at either eye's outer edge; the room as sharp across and down as ME2 (each eye 19.2 x 14.6 px per degree, mode 1 had 14.6
  x 7.3). If a flare sits off its lamp, `[Stereo] flareWindow = 0` shows the engine's own placement (off, differently per
  eye) and `MetricEyeFrustum = 0` the old mode 1. Still open (question 17 (b)): `[Stereo] windowEyes = 1`, the HUD panel's
  elements on their world points in a scene with a HUD, before it becomes the default.
- [ ] Changes of view on ME2 and ME3 (research/30 9.4, lane FXR): leaving the 3D cinema screen, a load's end, a menu and
  back: no single frame with the eyes swapped or the world jumping in depth.
- [ ] First person from the start (T01's R32; research/trilogy-first-person.md, lane FP3 2026-11-17; seen on the fake
  headset): ME3 now opens in first person with Shepard's head hidden, like ME1 and ME2 (it used to start in third person
  until K). Check: no head or hair in view, no shoulders in front of the eyes once the controllers are tracked, the eye at
  your height walking up to a wall or a railing and backing into one (the view must not jump back toward the body), the
  stick not tilting the view up or down, conversations still on the cinema screen.
- [ ] No cover snapping (T31; research/le3-combat-fixtures.md "First on the combat save"): on a mission next to cover, A
  doesn't snap Shepard into it; crouching behind it, hits from beyond it don't hurt, standing in the open they do. The
  game's "take cover" prompt may still show (not hidden on ME3 yet): report it if it does.
- [ ] The game's crosshair hidden (T14; research/le3-hud-panel.md "The crosshair hidden", lane CH 2026-11-17; unseen: the
  Normandy has no weapon): on a mission with a gun drawn, no crosshair in the middle of the HUD panel, only our ring where the
  hand aims, as on ME1 and ME2; no crosshair flashing at a hitch; the game's own sniper scope still shows when zoomed (if the
  game's zoom can be reached); the crosshair back on the flat game when VR stops.
- [ ] Hands and the gun (T21, T22; research/le3-body-pose.md): the raw controller against Shepard's hand (place, twist,
  reach), the gun in the grip, the two-handed support, standing and seated.
- [ ] Sights (T24): the eye box of the dot and the scope per weapon and optic mod.
- [ ] Holsters, and putting a gun away (T25; research/le2-vrik.md "ME3's holsters, from its own script", lane WP
  2026-11-16; unverified: no ME3 save here loads on a mission with a weapon): on a mission a grab at a slot switches to that
  weapon (the pistol at the right hip, the rifle at the right shoulder, the shotgun at the left hip, the sniper rifle at the
  left shoulder, the SMG at the front of the right thigh). By default a gun you let go stays in your hand (ME3 has no
  holstered state). To try ME1's behaviour, set `le3PutAway = 1` under `[Holsters]` in `ASI\LE3MEVR.ini` (the mod reads it
  within a second): letting go at its slot, or anywhere for 0.2 s, puts the gun away with the game's own holster animation.
  Watch for: the gun really gone from the hand and the HUD's weapon panel, the trigger doing nothing while it's away (four
  pulls: the log says `holsters: the game wanted to draw your weapon (...FireWeapon): refused` each time), a grab at a slot
  drawing it again, no stuck state (powers, melee, cover, a reload, a conversation and a cutscene with the gun away), and
  no error dialog or crash. Report what you see; it becomes ME3's default only once it works.
- [ ] Menus (T37-T39; research/le3-native-gui.md): our menu, calibration, the rail and wrist projection, the game's
  screens and the pointer.
- [ ] The game's screens on the wrist and in the room (T39; research/le3-native-gui.md "The game's screens on ME3", lane OM2
  2026-11-16): the Mission Computer and the map projected from the left wrist with the rail beside them, the War Terminal's
  War Assets standing toward the console, the Normandy visible behind them (not the dark nebula), the squad record still on
  the flat panel. Since lane OM3 (2026-11-17; research/le3-native-gui.md "The movie's mouse and the view behind a
  screen"): a ray and trigger or a fingertip press on a button of the Mission Computer opens its page, War Assets' entries
  take clicks, and with a screen up your view stays where you stood (your arm on the wrist screens; at the War Terminal
  Shepard's body is hidden while War Assets stands, or his arm on the console would cover it). Check: clicks land where the
  dot is, after pressing B too (the game switches between its pad and mouse modes); nothing of Shepard in front of War
  Assets; no jump of the view as a screen opens or closes. Report legibility, reach, and whether the screen's place feels
  right.
- [ ] The figure screens with the figure (T39; research/57 section 12, lane BETA14 2026-11-28; seen on the fake headset): the
  squad record (the rail's Squad, or the Mission Computer's), a mission's weapon loadout and, if you reach Shepard's cabin, the
  armour locker. Each stands on your wrist or in the room like the other screens, with the game's own picture of Shepard behind
  its buttons. Check: Shepard behind the UI where the flat game shows him; **turn and move your head: the picture inside the
  screen must stay a picture (it must not slide or swim with your head)**; around the screen the place you stood stays, frozen
  (it is the last picture of the level; turning far shows its edge); the ray and a fingertip press take; B goes back to the
  Mission Computer and the level comes back without a flat flash. Report whether the frozen surroundings bother you (option: a
  plain dark room instead).
- [ ] ME2's armour locker and squad selection with the figure (T39; research/57 section 12, lane BETA14): the locker in
  Shepard's cabin stands by the locker with Shepard in his armour behind its buttons, the cabin held around it; the squad
  selection as before. Same checks as ME3's.
- [ ] Close on the rail (T38; research/le3-native-gui.md "Close from the area map", lane OMX 2026-11-17; seen on the fake
  headset): open the map from the wrist (the rail's Map), then press the rail's Close: the map folds back into the Mission
  Computer for a quarter of a second, then that closes too and you are back on foot. The same from the squad record, the
  journal, the Mission Computer itself, and after opening the Mission Computer with the left controller's menu button (where
  it reaches the game). Watch for
  a screen left up, a flash of the Mission Computer in the wrong place, or the rail staying open after everything closed.
- [ ] Cinema (T15; research/le3-dialogue-cinema.md): the screen fixed in the room, the reply wheel and subtitles readable,
  the interrupt prompt and its triggers.
- [ ] Melee and traversal (T34, T33; research/le3-melee-audit.md, research/le3-traversal-adapter.md): no accidental
  strike while handling the gun; the horizon and heading through a ladder, a vault and a roll. ME3's stroke melee is on by
  default since 2026-11-17 (lane DEF2, as on ME1 and ME2; `[Throwables] melee = 0` turns it off), B is squad placement's
  (lane MEL), and the heavy "chamber and strike" stays opt-in until question 7 (`mevr melee heavy-gestures on`). In a fight:
  a fast stroke of either hand at an enemy within reach melees with the gun out, a stroke while aiming or reloading doesn't;
  the checks of research/le3-combat-fixtures.md "Melee on the first combat save", then the feel.
- [ ] Leave (T37, question 16; research/28 "Leave"; not seen in the game: no save reaches its levels): in the Citadel DLC (a
  party conversation, the dance floor, the casino race, the combat simulator's summary) Leave on our menu's top bar does what
  B's tap did; nowhere in the base campaign.
- [ ] Galaxy projector (T42; docs/galaxy-projector-handoff.md "2026-11-17", lane GX): at the CIC's console press A: the map
  opens as a disc lying on the projector (the CIC around it in stereo, no flat screen), the system's names and the Exit/Scan
  prompts on the same disc; look around and lean; the map's depth (the planets above or below the disc), the labels on their
  objects in both eyes, legibility at the console, comfort, GPU cost (two captures). The map's own controls on the
  projector (the left stick flies the Normandy, LT scans, A at a relay), X back to the room. Not yet: travel, orbit and the
  scan through it.
- [ ] The omni-blade and the roll (lane AU8; research/le3-combat-fixtures.md "The omni-blade with the gun put away"): put the gun
  away (let go of it), make a fist with the right hand (grip and trigger) and strike at a trooper: the class's heavy melee
  (the Soldier's omni-blade punch, a Vanguard's or Adept's biotic one) hits it; an open hand doesn't. The game's melee
  camera stays first person since lane BETA13 (2026-11-28; it was third person for that second). A roll (forward and A): Shepard's body and the gun in hand vanish from view for
  the roll and come back after it; say whether that, or the body seen rolling, is better.
- [ ] Performance (T07, T10; docs/me3-overall-goal-handoff.md section 4): frame pacing in a real headset; the desktop
  mirror's cadence and the null driver's rate say nothing about it.
