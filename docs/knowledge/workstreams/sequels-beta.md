---
type: Workstream
title: ME2 and ME3 to a beta
description: What is left to take Mass Effect 2 and 3 to a beta (lane BETA1's audit of T01-T61 against main 1a718bf2, 2026-11-27) - the beta blockers, the unification gaps, the verification debt, the owner's decisions, the headset checks, the post-beta list and the order of lanes - and what lane BETA2 closed of it.
tags: [me2, me3, beta, process, performance, installer]
status: draft
timestamp: 2026-11-27T22:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-27T20:00:00Z }
---

# The owner's words (2026-11-27)

"Evaluate all of the pending work which is required to finish up the unification to get Mass Effect 2 and 3 into a beta
state." The standing rules apply: ME2 and ME3 continue ME1 (its systems and defaults, deviating only where the game forces
it); one shared core with per-game adapters, never another game-specific copy; nothing depends on a controller's menu or
system button (a Quest 3 over Link is the audience); players are never asked to change runtime settings.

# The headline

- **The sequels are close to ME1's parity in code.** Both sequel renderers call 59 of the 66 common seams (the generated
  seam table at the end of [the ledger](../../trilogy-parity-ledger.md)); nearly every game module has `run` status on LE2
  and LE3. What is open is verification, the first hours of each campaign, and performance on the audience's headset.
- **Neither campaign's opening has been played through**, by script or by the owner. ME2's new career stopped at Lazarus's
  first cover tutorial on 2026-11-26 (fixed in code since, `game/ScriptedCover`; one of three tutorial checks heard
  "yes" on the fake headset). ME3's Earth prologue and Mars were never played: no save, ladders, ME3's cover checks and
  vaults with no default VR route.
- **Performance on a streamed Quest is unmeasured on both sequels.** Both render two full scenes a frame (no one-Draw);
  ME3's render thread measured 10.77 ms of an 11.1 ms budget at Save 31's CIC (research/49, 2026-11-23): the CIC's 7,000
  draws plus waits for GPU results, which the early frame wait removes (lane BETA11, research/94). ME1's
  streamed-Meta frame pacing was missing on both until lane BETA2 (below).

# Where it stands (2026-11-28, after lanes BETA2-BETA9)

The tables below are lane BETA1's audit; this list is what is left of them now. Main is 555abe4c; **the installed builds
(ME2 and ME3 0.4.1+1a718bf2e5) have none of the lanes' fixes**: `tools\play-latest.ps1` installs main.

- **Closed:** B2 (ME3's double A on by default, kept so on 2026-11-28 with Mars' gondola open), B7, B9, T10's pacing, T43's
  recenter; the hitbox on all three games (the drawn body: nothing built for bullets); **B5 in code and on the fake headset (lane
  BETA10, below): the cast composed off the drawn body on ME2 and ME3, a base pose for every mesh; the headset's look is left.**
- **ME2's first hours (B1):** Lazarus passed from LS7 to LS110 by script. Left: LS15 and LS25 (the native cover check), LS120 (the
  Illusive Man's call, then the exit, which waits for 3 spent power ranks on the squad screen), the load into Freedom's Progress;
  there, `200Vorcha`'s fight, the follower check (`400Turrets`: the squad volumes' real bounds), the heavy mech, the loot's
  minigames, T15's interrupt at Veetor (the fixture exists).
- **ME3's first hours (B3):** 17 of the 18 crossings (Menae's eight past the 500 gate on 2026-12-24, from the mission saves) and 3
  of the 7 ladders by script. Earth's slide with first-person scenes on takes the view down with Shepard (2026-12-24,
  `worldReachJoins`). Left: Mars' gondola with the cable car docked, the other ladders, a prologue played through as a new career.
- **Lane BETA12 (2026-11-28):** T41 ME3's wrist status and gun panel built and seen on the combat fixture (the squad's portraits
  and the headset left); T25 the draw-follow on both sequels and ME3's Holster button wired (the button since removed on every
  game, the owner's answer of 2026-11-28); T39's figure
  and locker not ported (why, and a cheaper route: research/57 section 11).
- **B4, performance (lane BETA11, 2026-11-28, [research/94](../../../research/94-sequel-performance-pass.md)):** measured at ME2's
  Lazarus (three fixtures), Freedom's Progress and the Normandy, ME3's CIC, Firebase Dagger and Earth's prologue. The render
  thread sets the pace everywhere; its visibility step is mostly waits for GPU results the late frame wait leaves unrun, and
  `earlyFrameWait = 1` halves it (Earth 31.6 -> 7.3 ms). The other levers and the modes move 0.1-1 ms; FSR never runs on ME2.
  The owner's answer to question 21 (2026-11-28): ME1's auto on the sequels, the early wait for every headset but a streamed
  Meta one (built); the Quest run's lines are in the headset checklist.
- **Unification gaps closed by lane BETA13 (2026-11-28, [research/95](../../../research/95-action-cameras-focus-thespian.md)):**
  T34 ME3's melee and hit cameras first person (the camera within 14-17 units of the eye through a stroke and a knockback, was
  110-190 behind); T36 the focus pause undone on ME2 and ME3 as on ME1; T48 Thespian's skip on the sequels (experimental, off).
  Left: a cover entry's camera and ME3's spoken selection (the fake headset has no focused XR session) in a headset.
- **Lane BETA14 (2026-11-28, research/57 section 12):** T39's last gap, the UI-world figure on both sequels: the squad record,
  the loadout and (unreached) the armour locker stand in the room or on the wrist with the game's own picture of Shepard behind
  them, the level held (frozen) around; left: the locker in a cabin and the headset (does the frozen surround bother?).
- **Not started:** the combat sweeps (ME3's fixture, ME2's Save 4 debt below), the other unification gaps below; B8 (our loader on
  a sequel) needs the owner's OK to swap LEBinkProxy for one run.
- **The owner's:** the decisions below (Q1, Q7, Q17 (b), Q19, the per-game performance defaults, what beta means per game) and
  the headset checks ([notes/headset-checklist.md](../../../notes/headset-checklist.md)). Saves for them: ME2's Lazarus fixtures
  at level states 35, 65, 82, 90 and 120 and the one before Veetor's door, kept locally in `%LOCALAPPDATA%\MEVR\beta-fixtures`
  (its README says which career folder and slot each goes in, and what to try there); ME3 has none (Earth's crossings are in the
  prologue of a new career).

# Beta blockers (what a player meets in the first hours)

| | what | size | the work |
|---|---|---|---|
| B1 | ME2's Lazarus run-through (T31, T05): `LS7_Cover_Tutorial_A` stopped the owner; LS15 and LS25 (the native `SFXSeqAct_IsPawnInCover`) unverified; other Lazarus gates (the reload tutorial's `SFXSeqEvt_TutorialReload`, squad-order and power prompts) unchecked | medium | a Kismet census of every tutorial check, then a scripted walk from the first save to the shuttle |
| B2 | ME3 has no default vault or climb-up (T33): cover snapping refused, the double A opt-in (`gTraversalGestures` false), the sprint withdraws the storm intent | medium + a yes | a census of mantle and climb nodes on the main path; ME2's double A with the step to the slot on ME3, on after the owner's yes  **built (lane BETA7); on by default since lane BETA8's run** (9 of the 18 places crossed, every one the fixture reaches in its mission's state; research/81 section 9.9); left: the headset check and the unreached places in play |
| B3 | ME3's first hour never played (T57, T31, T55): no prologue or Mars save; `BioD_ProEar_200`'s ladders (6.2 m, 4 m) seen only at Firebase Dagger; ProEar's native cover checks | medium | a new career by script (or `open BioP_ProEar`), the prologue and Mars walked, fixed as they stop |
| B4 | performance and pacing on a streamed Quest (T10, T08, T07): two scene renders a frame; R24 missing; ME3's 10.8 ms unexplained; no headset frame numbers | medium + a run | **pacing ported by BETA2**; **the pass at 8 heavy places done (lane BETA11, research/94)**: the late frame wait doubles the render thread on both (the early one: ME2 Lazarus 9.8 -> 5.2 ms, ME3 Earth 31.6 -> 7.3), ME3's 10.8 ms is the CIC's 7,000 draws; left: the owner's question 21 and the Quest run with fpsVR; **ME3 at 90 Hz on the fake PS VR2, 2026-12-24**: 71 fps at the CIC, 70-86 in two fights at the shipped settings, Hybrid 83 at the CIC (research/94, last section) |
| B5 | the cast animation in front of the eyes on every power (T55, rule 33): ME2's torso or right arm 0.3-0.5 s into a cast, ME3's right arm leaving the rifle (research/86 section 10 item 3) | medium | the cast additives into the base pose and `game/PoseCovers` on both; `power-vfx-audit.ps1` before and after **built and measured (lane BETA10): ME2's cast moved the Camera bone 1.4 m back (the camera hangs on it), ME3's carried the rifle 68 cm off the hand; the cast cover and a borrowed base take both to 0.0-0.3 cm (research/76 section 14); left: the headset** |
| B6 | ME2's bypass and hacking minigames by fingertip (T39): no clicks in the owner's 2026-11-18 run, the pointer at the window's right edge | medium | the fingertip's mapping on the wrist screen; whether the sticks still work as a fallback |
| B7 | MEVR Setup's `--launch` on a stale Steam pid (T52) | small | **fixed by BETA2** |
| B8 | our ASI loader never seen loading a sequel (T51, T52): every game here runs LEBinkProxy | small, blocking if broken | one Launch per sequel with our `bink2w64.dll` (`MEVRLoader.log`: `-game 2: started`), with the owner's OK to swap LEBinkProxy for a run |
| B9 | two untriaged ME2 crashes of 2026-11-26 (T53) | small | **triaged by BETA2** (below) |

# Unification gaps (ME1 systems missing or forked on a sequel; not blocking)

- T10/R24 frame pacing: ported (BETA2). T08 R02-R05: one-Draw and the replay, large, "not now".
- T17: the Performance modes greyed on both (bundle the levers that exist: size, FSR, foliage).
- T41/G28: ME3's wrist status and gun panel (its HUD crops): **built by lane BETA12** (ME3's own bands in the shared core, the LE3
  host's `hudPieces` on; research/41 "ME3's HUD pieces"); the squad's portraits unmeasured (a squad in the fixture faulted the game
  at the loadout: research/le3-combat-fixtures.md). T39/G23: the UI-world figure and the armour locker on both: ~~not ported~~
  **built by lane BETA14 by section 11's route** (research/57 section 12): a figure screen keeps its UI world, the renderer's flat
  render is the picture behind its UI on our panel (a fixed picture: it doesn't move with the head), the eyes held on the last
  clean pair; seen on ME3 (the squad record in the room and on the wrist, a ray click, a fingertip press, B back; the mission's
  loadout) and ME2 (its squad page); the armour locker not reached on either (the cabin is behind the elevator). Differs from
  ME1: the level around is frozen, not live.
- T36: ~~ME3 stops animating skeletal meshes without window focus; ME2 unknown~~ **ported by lane BETA13** (research/95 section
  2): both sequels pause exactly as ME1 does, and ME1's `game/FocusPause` undoes it on all three (ME3 measured: 0 to 3,415
  `UpdateSkelPose` calls per 5 s without focus).
- T43/T13: the sequels' controller recenter needed the menu button: **ME1's right stick double-click since BETA2**.
- T50/G38: sound placement on Wwise (OpenAL Soft is n/a: neither sequel's exe uses OpenAL). Large, no design yet.
- T34: ~~ME3's action cameras (melee, hit, cover entry) go third person~~ **first person since lane BETA13** (the melee and the
  knockback measured; the cover entry not reached by script); the heavy "chamber and strike" is opt-in (Q7).
- T25: the quick grabs' draw-follow is ME1-only; ME3's Holster button is greyed though `le3PutAway` is its default. **Lane
  BETA12:** the draw-follow on both sequels (`game/Holsters`, each game's draw asked again; research/19 section 14 "The sequels");
  ME3's Holster button wired to the shared put-away; **no Holster button on any game since the owner's answers of 2026-11-28**
  (a let-go at the holster is the way: "it wouldn't need its own button", "Holster should come off all 3").
- T48: ~~no mute or `SkipNode` on either sequel~~ **the skip on both since lane BETA13** (experimental, off): ME2 checked by
  script (the plot equal to the stick's, saves compared); no mute before it (Wwise); ME3's spoken pick is the headset's.
- Refactors: T16 (ME3's own `Le3SceneCapture`), T57/Forks 4 (ME2's vault onto `climb::Adapter`), T05 (runner and save
  tools), T02 (LE1's own composition). T35/G44: the Hammerhead and the Atlas, later by decision.

# Verification debt (built, unseen; the check that closes it)

- **ME3's combat sweep on `me3-combat.ps1`, unattended:** T22 hand aim (`hand aim: shot N:`), T23 view level and kick, T14
  crosshair, T24 dot and holo (`sights.ps1 -Game LE3`), T31 VR cover, T34 the light stroke (`melee.ps1 -Game LE3`), T19 body
  bounds with hands, T28's Interpolate flag.
- **ME3 with a squad:** T46 placement, orders and the answer (`place.ps1 -Game LE3`), T45 the wheel at the hand: the
  fixture's `FinalizeParty` needs members.
- **ME2 on Save 4, unattended:** T45/G57 the wheel at the hand, T46 attack and power orders, T25 the combat let-go and the
  SMG slot (a Vanguard from `tools/qa-combos`), T23 aim-assist zeroing, T29's late start (`posture-walk.ps1 -Phases start`),
  T30 snap turn and the walk toward the hand.
- **Lazarus:** LS15 and LS25 (`mevr cover scripted test`, `crouched-cover.ps1`): part of B1.
- T15 Veetor's interrupt (the pre-Veetor save exists since lane BETA9: research/le2-tutorial-gates.md "Lane BETA9"); T42 ME2's landing, the orbit scanner by ray and ME3's scan, orbit and probe
  (`galaxy.ps1`); T47 voice orders (`voice.request wav` per game); ~~T48 ME2's srText cards~~ (seen by lane BETA13); T44 ME3's biotics cast at a hostile
  (`biotics.ps1 -Game LE3` with `power-arc-cover.ps1`'s spawn); T13 the tilted recenter (a replay that feeds a tilted base);
  T37 ME3's menu pause; T39 the sequels' own GUI tags (Normandy fixtures); T58, T59, T21 (fingers, hand
  contact, the gun in either hand). T51/T52 our loader and Setup's repair and uninstall on a real sequel need the owner's OK.
- T01: R33 (hotkeys only with the game in front) and R34 (no off-thread ProcessEvent on ME3): a grep of the owner's logs.

# The owner's decisions that gate beta

- **Q1** the sequels' picture defaults: the Quest profile puts 39% of a dark ME2 frame under the LCD's black floor; the
  PS VR2 neutral or brighter; ME2's `DisplayGamma`.
- **Q7** ME3's roll/evade input (refused on foot today) and the heavy "chamber and strike".
- **Answered 2026-11-27** (the owner: "Let's move forward with your recommendations"; docs/trilogy-plan.md "Open owner questions"): ME3's double A on by default as on ME2 once the climb-up, the step and the cue are on ME3 and a run has crossed its 18 places (B2); the hitbox: nothing built for bullets once the A/B confirms the drawn body, ME1's aim at the drawn chest only if its A/B shows it at the pawn (T31); hacking by the sticks and A for the beta, the fingertip as left-stick input after it (B6); the heavy weapon by the game's weapon wheel (LS36). After lane BETA7: ME3's double A with the gun held, as ME2's, and the controller guide's double A line with the flip (B2).
- **2026-11-18 night:** share the seven values ME2 kept (`steadyIdle`, the pistol sight, the reticle, the voice device and
  model, the wrist list, the cockpit script).
- **Q19** backing up with the weapon away; the sequels' eye distance after the AU9 A/B; **Q17 (b)** `windowEyes`.
- Per-game performance defaults beyond the second eye (`umbraQueryWait`, `minScreenRadiusPx`, one-Draw) if B4's pass shows
  gains, **and the early frame wait on the sequels for headsets that aren't streamed Meta ones** (BETA2's question below).
  **Measured (lane BETA11, docs/trilogy-plan.md question 21, research/94 section 9):** the early wait halves both sequels'
  render thread off a streamed Meta headset; recommended (a) ME1's auto on the sequels, the Quest's late wait until its run.
  **Answered 2026-11-28 (the owner: "default to me1's rule"): (a), built.**
  The other levers stay as shipped (`umbraQueryWait`/`ue3QueryWait` 0 trade the waits for 25-45% more draws; dynamic shadows,
  ambient occlusion, grass and the modes' size move 0.1-1 ms); one-Draw stays post-beta: with the early wait no place measured
  needs it on this CPU.
- What beta means per game: which features must be headset-accepted, and whether ME3 waits for ME2 (rule 20: ME2 first).

# Headset-only checks, grouped

[notes/headset-checklist.md](../../../notes/headset-checklist.md) section 8 and its ME2 and ME3 parts have the lines.

- **Picture and comfort:** T06 fusion, T09 life-size and ME3's lamp flares, T03 dark scenes, T10 the Quest's rate after
  loads (fpsVR), T56 depth with Virtual Desktop's SSW, T20 an OBS capture.
- **Body:** T27 calibration per controller type, T21 floor and height (standing, seated, crouched), the forearm twist, hands
  while walking, the eye-distance A/B, the hit flinch, T55's base pose and stepping legs.
- **Controls:** T43 the both-sticks hold and the right stick double-click, T38 ME3's wrist tap, T37 the menus, T25 holster
  reach, T32 sprint, T34 melee, T30 snap turn and vignette, T31 crouch and "magnetic" cover, T33 vault distance and cue, T57
  ME3's ladders.
- **Combat and squad:** T24 the sight's eye box, T44 the push, gesture targets and biotic haptics, T45 and T46 the wheel at
  the hand and the B arc, T47 a real microphone.
- **Scenes and screens:** T18 title and loads, T15 cinema and interrupts, T39 ME2's hacking by fingertip, T42 the galaxy
  projector, T49 first-person conversations (experimental; ME2 audited as ME1 by lane AUD2, research/96: its regression set
  `tools/sequel-conversation-audit.ps1`, the stick no longer walks through walls; the owner's answers of 2026-11-28: the start at
  Shepard's mark with a ring on the floor, `worldStartPlace = scene`, the default, and the walking rule of research/97 section 5.6,
  no walk with the wheel up, in the game's black, on a moving lift or during a scene action, the circle following a walk-and-talk),
  T35 ME3's mounted guns.

# Post-beta, or later by decision

T26 the reload by hand (to be redesigned with the owner); T35 the Hammerhead, Skycar and Atlas, ME3's moving guns; T08
one-Draw on the sequels; T49 and T48 ship experimental and off; T54, T55's Phase 3 extras, T58's treatments, T59's dash and
other kits, T60 temporal upscaling, T56 depth (off); T50 Wwise sound placement; the refactors (T16, T05, Forks 4, LE1's T02).
Dropped: HDR, the classic menu tab (G56).

# The order of lanes

At most two lanes at a time, one game run at a time (`tools/le2-halcyon-run/run-lock.ps1`).

1. **Wave 1.** L1, ME2's first hours by script (holds the ME2 runs): the tutorial census, Lazarus to the shuttle (B1),
   Freedom's Progress to Veetor (a pre-Veetor fixture for T15), Save 4's items, hacking by fingertip (B6). L2, no game run
   (**lane BETA2**): pacing (B4, T10), Setup's stale pid (B7), the recenter (T43), B9's triage, the plan and ledger refresh.
2. **Wave 2.** L3, ME3's first hours (prologue, Mars, the traversal census, the double A once the owner says yes; B2, B3).
   L4, the body during casts and actions (B5), ME3's action cameras (T34), ME3's HUD crops (T41).
3. **Wave 3.** L5, the combat sweep (ME3's fixture with two squadmates; ME2's Save 4 items). L6, the performance pass (heavy
   spots per sequel; ME3's 10.8 ms; per-game levers for the owner).
4. **Wave 4.** A beta package (`tools/package-release.ps1 -Games LE1,LE2,LE3`); our loader and Setup's repair and uninstall
   on one real sequel with the owner's OK (B8); the owner's headset pass on ME2, then ME3 (Quest 3 over Link and over
   Virtual Desktop, with fpsVR), the decisions above asked first.

# What lane BETA2 closed (2026-11-27, no game run)

- **B4/T10, frame pacing:** `plugin/QuestPacing` in all three hosts, the sequels through MevrSeams group 7 in their
  `RunFrame` (research/22 "Frame pacing on the sequels"). On a headset that isn't a streamed Meta one nothing changes.
- **T43/T13, the recenter:** ME1's right stick double-click on the sequels' controllers (`gamepad::RecenterFromStickClick`).
- **B7/T52:** Setup's Steam check takes a live `steam.exe`, never a stale `ActiveProcess\pid` (research/33 section 19).
- **B9/T53:** the 20:22 fault was in the game's own level load of the Lair's locally modified chase packages (the Skycar
  lane's lip-sync experiment, since restored); the 21:05 fault was `UWorld::SpawnActor` writing into a level whose actor
  array had no data, called by the mod; which module asked could not be resolved (its hot-reload copy and PDB were rebuilt
  over). Recorded in [docs/le2-skycar-research.md](../../le2-skycar-research.md) "Two crashes of 2026-11-26" with the run
  that would confirm it.

# What lane BETA3 found (2026-11-27, three ME2 stretches on the fake headset)

- **B1, the census** ([research/le2-tutorial-gates.md](../../../research/le2-tutorial-gates.md)): every Lazarus and Freedom's
  Progress gate that waits for a player action VR routes differently. Who fires each `SFXSeqEvt_Tutorial*` is the game's
  `BioPlayerController.GenerateTutorialEvent`; QuickCast and OrderHenchman (VR never calls `TryUsePower` or
  `HenchmanOrderHoldPosition`) have no instance in either level; Zoom and WeaponSwitch only cancel hints. Blocking and unseen:
  LS36 (the heavy weapon equipped: the game's weapon wheel, no holster slot), LS65 (Pull cast at a squad), LS85 (FirstAid cast;
  on the hand wheel), Freedom's Progress's squad-direction check (Jacob and Miranda inside cover volumes: the B arc's ring).
- **Seen:** LS7 (ScriptedCover, again), LS10 end to end (the clip's touch, the game's automatic reload, the tutorial's state and
  save), LS40's event (`GenerateTutorialEvent <- StormOn` through game/Sprint). Lazarus was not walked to the shuttle: its later
  sublevels aren't streamed at Save_0001 and ME2's runner can't stream them; Freedom's Progress to Veetor not reached.
- **T43:** the right stick double-click recenters on ME2 (`halcyon le2 bridge: the right stick double-clicked: recenter (ME1's
  controller recenter)`); a single click and a 0.6 s hold don't. **T10:** pacing inert on SteamVR (`quest pacing:
  pacingRecovery=auto effectiveActions=0`, `eligible:false`, nothing entered or recovered).
- **B6:** the bypass opens by script on Save 4 (`mevr activate` of a `BioSeqAct_SkillGame_Bypass`) and stands on the wrist, but
  a replayed ray and trigger never moved the minigame movie's mouse (`mevr guimouse` (0, 0) before and after). Not fixed.

# What lane BETA5 found (2026-11-27, one ME2 stretch on the fake headset)

[research/le2-tutorial-gates.md](../../../research/le2-tutorial-gates.md) "Lane BETA5".

- **The runner's trap (fixed):** a stretch ends with `tools/le2-halcyon-run/finish.ps1` from its finally (`-Stop` asked again
  if it fails, then the restore whatever the stop said, every failure named); each `-Stop` asks three times over a minute. Used to
  end this stretch: `verification: 0 differences`.
- **Lazarus by its level states:** `ProCer_LevelState` (plot int 477) drives every room's tutorials; a save restores it with the
  rooms' streaming, so `tools/le2-halcyon-run/lazarus-fixture.py` writes run fixtures at states 35, 65 and 85 (the save tool edits
  the streaming flags now). Teleports don't stream ME2's rooms (by position, natively), and a pawn put in an unstreamed room falls.
- **B1 gates:** LS35 (A with the gaze at the point of interest) and **LS36 (the heavy weapon by the game's weapon wheel: the left
  trigger held, the left stick, A) pass**. **LS65's forced cover is refused** (`SFXSeqAct_ForcePlayerIntoCover`, ME2 and ME3, in
  any game mode; it ran during a save's load and left the controller in a cover state). **Open:** LS65's Pull is Jacob's (a
  squad power order: `SquadOrderUsePower` ran, no cast seen, T46), LS85's First Aid (the hand wheel's cast started, the tutorial's
  `OnCastAt` on the player never fired). The shuttle and the Normandy were not reached.
- **B6:** the GUI-event route reaches ME2's bypass handler, but the handler takes only the left stick's axes and its PC movie's
  own mouse isn't moved by GuiKey: the sticks are the working fallback; the fingertip needs the pointer turned into stick input.
- **Not done:** Freedom's Progress (the follower check, Veetor, a pre-Veetor fixture), the hitbox confirmation, Save 4's debt.

# What lane BETA6 found (2026-11-27, one ME2 stretch on the fake headset)

[research/le2-tutorial-gates.md](../../../research/le2-tutorial-gates.md) "Lane BETA6".

- **B1, Lazarus: LS65, LS80, LS82, LS85 and LS87 pass.** ME2's squad power order never reached the squadmate's AI
  (`SquadOrderUsePower` queues nothing there): it now goes the game's own power wheel's way (`HenchmanOrderUsePower`, then the
  squadmate's `OnPowerOrdered`), and Jacob's Pull passed LS65, Wilson's ordered Overload LS87. A VR player orders a squad
  power by voice or on the game's power wheel (the right stick click held, the left stick, A). LS85's First Aid passes from
  the hand wheel once Wilson is in the squad: BETA5's state-85 fixture had skipped LS80 and LS82 (Wilson's conversation, the
  medi-gel station); `lazarus-fixture.py --state 82` starts there. First Aid on ME2's hand wheel is a self power now (the game's
  `PowerType` PARTY). Not reached: the shuttle bay (a scripted walk stuck on the way, no VR gate there by the census), the
  briefing, the Normandy.
- **Not done:** Freedom's Progress's follower check and Veetor (and T15's pre-Veetor fixture); the hitbox A/B on ME2 and ME1
  (no enemy that fires at Shepard in the reachable fixtures: research/23 10.8.5 "Lane BETA6"); Save 4's verification debt.
- **B6:** the bypass by the sticks and A reaches the game's handler (the stick, A starts it); finishing one is the owner's
  headset check (a script can't read the nodes in time).

# What lane BETA9 found (2026-11-27/28, two ME2 stretches on the fake headset)

[research/le2-tutorial-gates.md](../../../research/le2-tutorial-gates.md) "Lane BETA9"; research/23 10.8.5 "Lane BETA9".

- **B1, Lazarus to the shuttle: LS90, LS95, LS100 and LS110 pass** from a state-90 fixture (`lazarus-fixture.py --state 90`,
  Jacob and Wilson in the squad by their plot bools and henchman streaming states, the pistol loaded): A at the bay's door, the
  bay's deactivated mechs shot awake and finished by the squad, A at Miranda's point of interest and the conversations' wheel by
  the left stick and A; the game moved Shepard to the Minuteman Station at state 120 and saved there. **Open:** LS120, the Illusive
  Man's call (a trigger volume the scripted walk didn't reach), and the station's exit, which waits for 3 ranks of Shepard's powers
  spent (a levelled player spends them on the game's squad screen, which opens on the wrist from the omni-tool's entry; the fixture
  from a level-1 save has no points).
- **Freedom's Progress:** **T15's pre-Veetor fixture exists** (`lazarus-fixture.py --state veetor`, then `mevr save 995`: a
  normal-loading save at Veetor's door; A there made the door's autosave and opened Veetor's conversation). **Open:** the follower
  check (`400Turrets`): its squad volumes' places aren't their `Location`s (big brush pivots), so the B arc's rings (in front of
  the heavy-mech door) never touched them; the heavy mech's fight and `200Vorcha`'s own fight not played.
- **The hitbox (T31): measured on ME2, the drawn body.** With the drawn body 0.56 m beside the pawn the drones' shots hit at the
  same rate as over it; nothing is built for bullets on ME2 (the owner's 2026-11-27 decision holds).
- **Tools:** `mevr plot int|bool <n>`, `mevr save <990..999>`, `mevr god on|off` (the console's `god` does nothing in the shipped
  ME2); `tools/le2-halcyon-run/lazarus-shuttle.ps1`, `freedom-veetor.ps1`; `Steer-Shoot` shared in `tools/steer-common.ps1`, which
  learns a calibrated gun's pitch offset from the shots.
- **Not done:** Save 4's verification debt (above).

# What lane BETA4 closed (2026-11-27, no game run)

- **The hitbox question (T31; the owner's "use my eyes position"):** which shape the shots test, answered offline on all three
  games (research/23 section 10.8): a bullet passes the pawn's cylinder (`BlockZeroExtent = false`) and tests the mesh's physics
  bodies at the posed bones, so the hitbox already is the drawn body; the sequels' enemies aim at the drawn chest. The hit-rate A/B
  that confirms it per game is 10.8.5; the owner's question is now whether anything beyond bullets should follow (10.8.4).
- **B2's census (lane BETA4, 2026-11-27, offline; research/81 section 9):** by the levels' navigation graph (`--nav-graph`),
  ME3's prologue, Mars and Menae have 18 places only a vault (6) or a climb-up (12) crosses, the first in the prologue's
  climb-up tutorial; ladders (7), gap jumps (6) and drops (7) already have a route, the Citadel has nothing. ME3's double A is
  opt-in and never asks for a climb-up. Recommended, for the owner's yes: on by default as ME2's once a lane adds the climb, the
  step and the cue on ME3 (research/81 section 9.5), then B3's run-through of the 18 places.
- **T17, the Performance modes on ME2 and ME3:** ME1's three modes over the levers the sequels have (size, FSR, grass, ambient
  occlusion; no cull, no dynamic shadows), Balanced each sequel's shipped defaults (research/60 "The sequels' modes"); what each
  saves there is for L6 to measure.
- **B9's lesson (T53):** a hot-reload generation keeps its PDB and the sequel runner each launch's logs, so the next crash in a
  development run resolves (docs/le2-skycar-research.md "Two crashes of 2026-11-26"; the skill `crash-triage`).


# What lane BETA7 closed (2026-11-27, no game run)

- **B2's code (T33; research/81 sections 9.5 and 9.8):** ME3's double A has ME2's pieces: the slot (the game's own
  `FindCover(bWideCheck)`, else the cover list's nearest that vaults or climbs), the game's tests in ME3's own order
  (`TryCoverAction`, read from the script: `CanPerformClimb`, then the mantle's `CanPerformMantleSlow` through the mantle
  action's `CanDoCustomAction(31)`), the commit (`ClimbCover` 33, `MantleCover` 31), ME2's step to the slot (`StepWalk`, ME3's
  stick) and ME2's cue; a double A next to a ladder leaves it to the grip. Shared: `vr::traversal::ChooseCoverMove`, `PickSlot`,
  `DecideDoubleTap` (unit-tested) and `game/OneCallWrites.hpp`. ME1's and ME2's compiled code unchanged but for the new core
  functions (objects compared). **Off by default**; the flip is `kDoubleTapByDefault` in `game/Le3Traversal.hpp`.
- **B3's crossing run, prepared:** `tools/le2-halcyon-run/me3-crossings.ps1` reads the 18 places from the player's own game
  (`--nav-graph`; 18 on the installed game, as the census) and crosses each by a replayed double A, the 7 ladders by grip with
  `-Ladders`; offline tests in `test-session.ps1`. The order of checks for the game-run lane: research/81 section 9.8.5.
- **Answered 2026-11-27** (research/81 section 9.8.6): ME3's double A works with the gun held, as ME2's (the grips let through,
  ME3 builds only); the controller guide names the double A on the sequels in the flip's landing.

# What lane BETA8 closed (2026-11-27/28, the fake headset)

- **B2 and B3's crossing run (T33; research/81 section 9.9):** three faults fixed in `game/Le3Traversal.cpp` (the step on ME3's
  combat pawn, the climb's anchor, a vault slot `FindCover` misses); every place the fixture reaches in its mission's state crossed,
  9 of the 18 (Earth 4, Mars 4, Menae 1), each mission with the step and with a pistol held; **the double A on by default on ME3**
  (`kDoubleTapByDefault = true`), checked as shipped; the controller guide's A line names it on ME2 and ME3. Not reached: Mars'
  gondola (the cable car's script: cover off and the car not docked) and Menae's other 8 (Shepard died where the fixture put him).
- **Hitbox A/B on ME3 and ME1 (research/23 section 10.8.5):** ME3 the drawn body, 0.84 of the standing hit rate stepped 0.6 m;
  ME1's stepped halves kept taking hits (36 of the standing 43 against rocket soldiers, 6 of 7 against snipers), so option D
  isn't built; nothing to build for bullets on either. `tools/le2-halcyon-run/hitbox-ab.ps1` on every game.

# What lane BETA10 closed (2026-11-28, ME2 and ME3 on the fake headset)

[research/76](../../../research/76-no-authored-shepard.md) section 14.

- **B5's causes, measured:** on ME2 the cast is an additive (`PowerAdd` over `BioAnimNodeBlendByPower 'Power-*'`) that moves
  Shepard's Camera bone 1.4 m back, and the combat camera hangs on that bone: the view flew behind his body. On ME3 the cast plays
  in the custom slots (`Custom_Std_Upper`, `Custom_Std_Idle_Lower`) and carried the rifle 68 cm off the right hand and across the
  view (the hands stayed on the controllers). On both, the base pose was never applied in a fight: the armour is built at run
  time (never saved) and the gun is never put away, so the holstered idle it learns from never came.
- **Built:** the cast cover (`game/PoseCovers`, `mevr pose covers cast`): the cast's nodes compose as if no power played, the tree
  ticking it as the game wants (the release, the projectile: Throw's seen at 0.26-0.30 s and gone off at 0.39 s as before); and
  the borrowed base (`game/BodyBase`, `mevr body base borrow`): a mesh with no base of its own takes a saved one of the same
  skeleton until its own is learned.
- **Numbers, over the cast's window** (`skeleton-audit.py --still --arms --cast`): ME2 Camera bone 57-141 cm to 0.34 cm, chest
  11-25 cm to 0.00, right wrist 35-65 cm to 0.2; ME3 chest 13 cm to 0.00, pelvis 17 cm to 0.00, the gun 68 cm to 0.00.
- **ME1, the same rule** (its `Power` node): Throw's gun 12.8 cm in the hand to 0.00, the release still 0.57-0.60 s after the cast.
- **Left:** the headset's look (notes/headset-checklist.md); ME2's Pull hand contact with the pulled drone (ours, research/73).

# Citations

- [docs/trilogy-plan.md](../../trilogy-plan.md) (T01-T61), [docs/trilogy-parity-ledger.md](../../trilogy-parity-ledger.md).
- [research/22](../../../research/22-performance-levers.md), [research/33](../../../research/33-installer.md),
  [research/86](../../../research/86-powers-and-vfx.md), [research/23](../../../research/23-cover.md).
- [The release workstream](release-and-install.md); [how lanes are run](how-we-run-lanes.md).
