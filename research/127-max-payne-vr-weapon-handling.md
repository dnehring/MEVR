<!-- SPDX-License-Identifier: MIT -->
# 127. Max Payne VR's weapon handling against ours, and how to exceed it (2026-12-08)

**The ask.** The owner, 2026-12-08: a player called evilSheep's Max Payne 1 VR mod very stable; investigate its weapon
handling, and aim to exceed it.

**State: research and a plan.** Nothing here is built. Section 5's items G2-G5 are interaction designs: they go to the
owner as options first (memory: ask-before-interaction-designs). G1 is measured before anything changes.

## 0. Sources and what we may use

- [max-payne-1-vr](https://github.com/evilSheep/max-payne-1-vr) (v1.0.2, 2026-11-30) and
  [max-payne-2-vr](https://github.com/evilSheep/max-payne-2-vr) (v1.0.3, 2026-11-14; the older and larger project, the same
  author and the same systems). Read: README, CONTROLS, INSTALLATION, INDEX-GRIP, LICENSE, every release note, and 19 issues
  about guns, grips, scopes, triggers and two hands with the author's replies (MP2 #4, #7, #13, #16, #24, #31, #32, #37, #42,
  #45, #61, #75, #80, #91; MP1 #7, #11, #13, #15, #22). No independent review was found on the web (2026-12-08).
- **Licence: all rights reserved, no source.** Both LICENSE.txt files grant use and redistribution of the unmodified release
  packages only, and say the VR runtime's source is not included (MP2 #16: players asked for it; no answer). So, as for
  UEVR and TF2VR (CLAUDE.md "Licensing rules"): **concepts only, from their public text; never their code, and never
  disassemble, decompile or run their binaries.** Their release zip (MaxPayneVR-v1.0.2.zip, 3.4 MB) also holds a settings
  ini and the shipped per-headset gun calibrations ("Copies starting calibrations for the guns", INSTALLATION). Those
  configs are fair game for concepts, but downloading the zip needs the owner's yes: not done.
- Their engines: MaxFX (Max Payne 1 and 2) on D3D8 through d3d8to9 with OpenVR, one thread for game and render. That
  matters for section 2.

## 1. What their weapon handling is (from their docs and replies)

1. **The gun is on the controller and the body follows.** Independent aiming, dual wielding; the gun model is the
   controller's, the arms reach it by IK (MP2 #7: a player praises the full-body IK). When the author fixed the two-handed
   grip (MP2 #13, rc.66) he described the bug as the support hand snapping to the gun, leaving the drawn hand off its
   controller; the fix puts the gun where the hands are.
2. **One pistol calibration for every gun** (MP1 CONTROLS "Controller calibration"): Calibration Mode; with a pistol in the
   right hand, A freezes the gun in the air, the player moves the hand onto it as they hold a pistol, A again saves. Every
   gun follows that one hold, the left hand mirrored. Reset to Default gives the headset's shipped default; PS VR2 keeps
   its own. The installer ships starting calibrations per headset. Release notes keep correcting per-controller defaults
   (rc.66 the Quest's left-hand aim on a fresh install; rc.67 the Quest's handgun hand alignment).
3. **Two hands.** The support hand takes a grab point (the foregrip, or along the barrel: MP2 #13's reply); the gun then
   points through both hands. Two-handed pistols (Beretta, Desert Eagle, Ingram) on by default (rc.67). Two-handed long-gun
   recoil halved (rc.67). Grip Mode Hold or Toggle, and Toggle Off-hand Grip (MP1 v1.0.2, after MP1 #15: holding grip for
   long tired the player's hand).
4. **Scope Eye Lock** (on by default since MP2 v1.0.3): bring the scope near either eye and its eyepiece stays anchored
   there; the player aims with the other hand; pulling it away lets go. Sniper Zoom 2x-10x (3x default). One gun's eye
   relief was wrong for one character (MP2 #91): eye relief is per gun.
5. **Recoil moves the gun**, muzzle up. Players asked for it gone or reworked (MP2 #32: rifles feel bad, not muzzle up);
   the author keeps it and promised an option.
6. **Triggers**: each controller's own firing point by default, Trigger Sensitivity 20-95% of travel (rc.67 / v1.0.2), the
   Quest 3S given the Quest 3's point, repeated fixes for missed or late Quest 2 shots (MP2 #4, #80), and finger curl and
   pointing from the trigger's touch sensor.
7. **Physical everything around the gun**: manual magazines, slides, pumps and shells; a chambered round kept through a
   magazine change (+1, shown blue); the pump following the hand without creeping (MP2 v1.0.3); chest holsters, a shoulder
   holster, ammo from the hips, with haptics once per visit, never when the body moves a holster onto a still hand, at most
   every half second per hand (MP1 v1.0.2); Smaller Holster Zones; gun spinning; a weapon wheel; melee by swing speed.

## 2. Why it reads as "stable"

No measurement of theirs is public; this is the analysis, each point checkable on our side.

1. **The gun is drawn with the newest pose.** One thread asks OpenVR for poses and draws that frame at once: the gun on
   screen is the controller of that frame. **Ours is older by the engine's pipeline**: the host locates the controllers at
   the predicted display time of the frame the render thread is beginning (`plugin/HalcyonSequelBridge.cpp` `OnFrameBegun`,
   `plugin/HalcyonBridge.cpp` the same), the game thread (UE3: one frame ahead, `OneFrameThreadLag`, research/22) uses that
   sample for a tick that the render thread draws a frame or more later. The drawn gun follows Shepard's written hand in
   the same tick (ME2 log 2026-12-08 13:59: `weapon: follow check ... follows the written hand`), so the lag is all pose age:
   a frame or more [measure: section 6 step 1]. The compositor's reprojection hides head motion, not hand motion, so a fast
   swing shows the gun trailing.
2. **Nothing moves the gun but the hand.** No alignment assist sliding the sight onto the eye, no automatic pull, the same
   hold for every gun. Ours moved it several ways: the calibrated stance's sight move onto the eye line (8-12 cm on the
   owner's ME2/ME3 logs, research/126 section 1.3), the alignment assist, a rifle in one hand at its own stance (14-21
   degrees off the pistol's). The fixed grip of research/126 (033cabe6) removed the first three for the default player.
3. **The eye end of a scope is held by the head**, not the wrist (Eye Lock): wrist tremor stops counting at 3-10x.
4. **One hold, set by grabbing.** The player puts the hand on the frozen gun the way they hold it: position, pitch, yaw
   and roll in one step, with nothing to understand.

## 3. Side by side

| Area | Max Payne VR | MEVR | Verdict |
|---|---|---|---|
| Gun pose age at display | the frame's own pose | the pose of an earlier render frame | **behind** [measure] |
| One hold for every gun | yes (pistol calibration) | yes since 033cabe6 (fixed grip, or the calibrated pistol stance for every gun in one hand) | equal |
| Setting the hold | freeze, grab, save (6 DOF) | Gun angle slider (pitch only) or the guided calibration (aimed orbs, a minute) | **behind** in ease |
| Per-controller defaults | shipped per headset | `gun_hold::DefaultPitch` per profile key (pitch only) | equal in kind |
| Two hands | gun through both hands, grab points, two-handed pistols | gun from the grip to the support hand, a cupped pistol keeps the right hand's aim, shouldered stock (calibrated) | equal; theirs has more grab points |
| Scope | eye lock, 2-10x | the scope pulled to the eye along its line, virtual eyepiece, the game's zoom steps, picture-in-picture | ahead in optics, **behind** in steadiness |
| Red dots | none described | collimated dots and holos, the window seen through, the nearest eye | **ahead** |
| Recoil | moves the aim, muzzle up (complaints) | the model kicks, the aim and the shots don't (research/24 section 8) | **ahead** |
| Shots | from the gun | from the muzzle, converging on what the sight line hits | ahead |
| Triggers | per-controller firing point, 20-95% setting | the game's threshold on the pad's trigger [verify the point] | **behind** |
| Grip mode | Hold or Toggle, toggle off-hand | hold [verify] | **behind** |
| Holster haptics | once per visit, not when the body moves, rate cap | contact haptics while in a slot (`core/vr/Haptics`) [verify rules] | check |
| Gun against walls and people | not described | the gun stops at walls and people, shoots from where drawn (research/73) | ahead |
| Either hand | dual wield | either hand with roles swapped (research/89); no dual wield (the game has one gun) | n/a |

## 4. Where we already exceed it

The kick that never moves the aim; real sights (dots through their windows, scopes with a virtual eyepiece and the game's
zoom steps); shots converging on the sight line; the calibrated eye and sight line; the gun stopping at walls and people;
the body at the player's size (hands 1:1 on the controllers: `ik::body_scale::kOffWithin` is 0.002, so the reach scaling of
`ArmIk.cpp` applies only with `[Body] scale = off`); fingers. Keep all of these.

## 5. The plan to exceed it

Ordered by what a player feels as stability. Each item names its files and its check.

**G1. The gun drawn with a fresh pose** (no owner design needed; the default change needs the owner's yes after the numbers).
- Measure first (section 6 step 1).
- Fix: sample the controllers the game thread uses at the display time of the frame its tick will be drawn in:
  `predictedDisplayTime + depth * period` (depth from step 1; OpenXR's `xrLocateSpace` predicts a future time). Keep the
  render-thread sample for what the render thread draws itself (our quads, the menus). Where: `xr_host::OnFrameBegun`
  (src/plugin), a second locate for the game's sample; a setting `[Controls] handPrediction = auto|0|1` while it is judged.
- Check: step 1's frame count goes to 0 on the fake headset; the owner's headset says whether fast swings still trail.
- Exceeds theirs: equal pose age, plus everything in section 4.

**G2. Set the hold by grabbing** (interaction design: to the owner).
- Proposal: Weapon drawn > Weapon sight picture > "Set by hand": the pistol freezes in the air where the hand holds it,
  the reticle line from the aiming eye drawn on it; the player regrips the controller as they like and points the frozen
  gun at a far target, then A. Saved: the grip-to-gun rotation (pitch, yaw, roll) and offset for this controller type, as
  the fixed grip's stance (`gun_hold::FixedStance` grows from a pitch to a full trim). Both hands mirrored, as theirs.
- Exceeds theirs: the sight line is shown while setting it, so the hold puts the dot where the eye expects (the owner's
  aim in research/126); the Gun angle slider stays as the fine trim.
- Where: `core/vr/GunHold` (a full trim), `plugin/MainMenuSettings` + `assets/menu/main.rml` (the row), the freeze in
  `game/ArmIk` (the gun held at a world pose while the button is held), `calibration.ini`
  `[ManualCalibration.<key>] gunTrim`.

**G3. A steady scope** (interaction design: to the owner).
- Proposal: under ADS with a scope (`vr::ads`), pin the eyepiece at the relief before the aiming eye (we already pull it
  there along its line) and point the gun from the eye through the support hand when both hands hold it, through the gun
  hand's grip when one does: the wrist's rotation stops steering the scope. Leaving ADS (the corridor's exit) lets go.
  An option, on by default only with the owner's yes.
- Exceeds theirs: the game's zoom steps, the virtual eyepiece and the shoulder zone already exist.
- Where: `game/Sights` (the pull), `game/SupportGrip` (the two-hand line), `core/vr/Ads`.

**G4. Triggers** (a setting: to the owner).
- Verify what pull fires now: the pad's trigger value through `game/GamepadMapping` and the game's own threshold, per
  controller type (Quest, Index, PS VR2).
- Proposal: Trigger sensitivity in Controls (Controller default, 20-95%), a per-controller default table like
  `gun_hold::DefaultPitch`.

**G5. Grip toggle and holster haptics** (settings: to the owner).
- Verify whether keeping the gun needs the grip held on each game (holsters.ps1's let-go cases); if it does, offer Hold or
  Toggle, as theirs.
- Verify our holster haptics against their three rules (once per visit, never when the body moves the slot onto a still
  hand, at most twice a second per hand); adopt what is missing in `core/vr/Haptics` (no design question: a fix).

## 6. Measurements before building (each a script, no owner)

1. **Pose age of the drawn gun.** Tag each controller sample with the render frame it was located for, carry the tag
   through the game tick that used it (as the stereo pose tag does, ctest `mevr-stereo-pose-tag`), log the frame it is
   submitted in: `hands: the drawn gun's pose was N frames old at display (median, p90)`. ME1 and ME2 on the fake headset,
   AFW off and on.
2. **The drawn muzzle's noise with a still hand.** Replay a still hand (`make-ads-recording.py --grip-pitch 66`), read the
   muzzle per tick (`weapon::Current`) for 10 s: anything over 0.1 degree is ours (IK, kick, contact), since the replay has
   none.
3. **The scope picture's steadiness under a recorded hand tremor**: a recording with 0.3 degree, 8 Hz wrist noise
   (`make-ads-recording.py` grows `--tremor`), the angle between the scope's centre and a fixed target per frame, with
   and without G3.

## 7. Questions for the owner

1. G1's prediction on by default if step 1 shows a frame or more? (Recommended: yes, after the headset says swings stop
   trailing.)
2. G2 "Set by hand" as described, with the sight line shown? (Recommended.)
3. G3 a steady scope: on by default, or an option off by default?
4. G4 and G5: a Trigger sensitivity setting and a Hold/Toggle grip mode in Controls?
5. May we download their 3.4 MB release zip to read its settings ini and shipped per-headset calibrations (configs only;
   the binaries are never opened)?
