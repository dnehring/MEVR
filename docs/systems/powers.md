<!-- SPDX-License-Identifier: MIT -->
# Powers

The power wheel at the hand, casting by gesture, biotics and our power VFX. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## The power wheel at the left hand

- LE1 power wheel at the left hand ([research/55](../../research/55-hand-cast-powers.md), HostServices v28 `setPowerWheel`, v29 `setPowerLock`; `core/vr/PowerWheel`,
  `game/PowerWheel`, host `plugin/PowerWheel` + `PowerWheelDraw` + `PowerIcons` + `Glow`; `[PowerWheel]` in `ASI\LE1MEVR.ini`, appended by
  the module itself): on foot in VR, X held opens it at the left palm, fixed in the room, facing the eyes, with the player's mappable
  powers (the behaviour's `m_powers` through the shared table `FindPower`: the 2DA label, the shown name, discipline, icon); the left
  hand's travel toward a tile or the left stick picks; letting go of X equips (X tapped: a left trigger pinch, a left grip squeeze or X
  again). Equip = `BioPlayerInput.MappedPower` (journalled), which the push casts (the right stick click's tap no longer does, 2026-11-05).
  **The lock and the push** (research/55 section 7, `[PowerWheel] lock*`/`push*`): wheel closed, the left arm raised (`lockReachM` ahead of
  the eyes), the hostile nearest the left hand's ray (since 2026-12-11 where the hand points, the same on every controller:
  `body_calibration::PointingPose`'s direction from the aim pose's position, docs/systems/squad.md "The arc leaves along where
  the hand points"; the push's motion axis, the reach and the lent targeting's reach stay the runtime's aim pose, tuned on it)
  (`IsHostile`, not dead or dormant, `FastTrace` from the hand; 9 degrees to take, 16 to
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
  **Only what aims is pushed** (the owner, 2026-12-02, after Shredder Ammo and First Aid coached the push on ME2: "we only be doing
  the gesture-based attacks for things like biotics and tech attacks"): ME2's adapter takes each power's gesture by
  `SelfGestureByRule` (the table, then any `...Ammo` the gun's slap, then a power that aims at nothing, ME2's PowerType 3, the
  chest); the table knows ME2's `AntiOrganicAmmo` (Shredder Ammo) and `FirstAid`. **First Aid is the chest press**
  (`SelfGesture::ChestPress`, `Coach::ChestPress`; ME3's `FirstAid` too if its wheel shows one): the hand held to the chest (the
  chest's zone) and the left trigger pressed casts at once, each press its own; a press off the chest is answered "Hold it to your
  chest" (log `power wheel: First Aid: the left trigger pressed with the hand N m from the chest`). The grip still closes the hand
  (a closed hand in the zone never casts). While it's equipped and the left hand is off the foregrip, the trigger is the
  gesture's: `AdjustPad` withholds LB and LT from the game (ME2's LB shortcut would cast the mapped First Aid wherever the hand
  is) and `OwnsLeftHand` is true while a press is held. The trigger rather than the grip: the owner offered either; the grip
  closing the hand is how every gesture zone ignores a grab.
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
  the squad wheel shares it): orange light over see-through tiles, the chosen tile ME1 cyan, no rings, spokes or N7 mark; **a tile
  cooling down fills from its bottom** as it recharges, as the game's HUD shows it (the owner, 2026-12-01: "like water filling up
  a container"; until then a veil that faded and a border traced round): the part still to fill dark, a bright line at the
  level, level whatever the tile's angle (an arch's feet fill as two pools), the border bright again once ready
  (`DrawTile`, clip rects on the tile's own shape; offline `cooling.png`, `squad-cooling.png`); **the light
  comes from the omni-tool's display on Shepard's hand** (2026-11-06, the user: "actually connect to the omni-tool"; research/55 "The
  light from the omni-tool, alive"): the mod sends `omni_tool::DisplayWorld` in the left grip's frame (`View::source`, the View
  grew: host and mod together), the host puts it on this frame's grip and where the eyes see it on the wheel (`SeenInPlane`), the
  grip itself without a display, the gap without a hand; it moves (shimmering cones, pulses out to each tile, faster to the chosen
  one, a breathing core in turning rings, a flare at a new pick; log `power wheel: its light comes from`). **How to cast it is
  shown** (2026-11-06, the user: "instructions to show the gestures"; research/55 "How to cast it, on a card"): after an equip a card
  where the wheel was names the power, draws its gesture looping and says how to cast it (`vr::power_wheel::Coach`, unit-tested;
  `[PowerWheel] coach` 3 equips per power per session; gone at the cast or after 8 s, the Biotics and Tech card too since the
  owner's 2026-12-20 "that menu kind of stays way too long" (until then 20 s and through the first casts); on the hint's canvas), and the menu's
  controller guide has a Powers group (`guide_pick`, `guide_cast`, `guide_self`; X is "Power wheel"). The game's own Biomass from the game-art cache (Rajdhani without it), icons through
  `power_icons::Hologram`. **The game's own icons** (the owner, 2026-12-01: "using the games own icons would be best"): on ME1
  each power's `BioPower.GetPowerIcon` (the game's EPowerIcons, asked once per power) picks frame `value - 1` of the game wheel's
  icon sprite (`GUI_SF_InGameGui.PC_MainWheel`'s `IconFiller`: 39 vector frames, the powers, ammo, weapons, armour); **on ME2**
  (2026-12-02) each power's `SFXPower.Icon` (a field, read once per power name; log `power wheel: <name> (<tile>): SFXPower.Icon N
  -> the game's icon, frame N-1`) picks frame `Icon - 1` of ME2's own wheel's icon sprite (`GUI_SF_ME2_PowerWheel.ME2_PowerWheel`,
  Startup_INT, always loaded: a sprite not exported, id 150 in the shipped movie, found by its frame labels Pull and Shockwave; 74
  frames labelled by power, Drone@41, Pull@42 ... Biotic Charge@64, Fortification@65, Passive@66). The rule is ME1's: the power
  census's defaults put every power on its label (Pull's Icon 43 on Pull@42, CombatDrone 42 on Drone@41, Shockwave 50 on
  Shockwave@49, BioticCharge 65 on Biotic Charge@64, Throw 25, Warp 26, Singularity 27 and Barrier 22 on ME1's frames 24, 25, 26, 21),
  and the game confirmed it on the fake headset (2026-12-02, session `20261202-001400-963-LE2-power-icons`: Save 4's Soldier, then
  tools/qa-combos' Adept and Engineer, `mevr powerwheel biotics off`, `tech off` and `unlearned on` so every power had its own
  tile, `powers.ps1 -Only look`): seventeen powers read their Icon live (AI Hacking 6, First Aid 21, Throw 25, Warp 26, Singularity
  27, Combat Drone 42, Pull 43, Concussive Shot 44, Disruptor Ammo 45, Slam 46, Shockwave 50, Overload 52, Cryo Ammo 56, Incendiary
  Ammo 57, Incinerate 59, Cryo Blast 60, Adrenaline Rush 63; no evolved instance among them: in the census no evolution sets its
  own Icon, so it keeps its base's) and every tile showed its
  own power's picture (Icon itself would have put Power Armor on Adrenaline Rush). The movie the game wrote to the cache is byte
  for byte `mevr-rig movie`'s export. The frame goes out as `vr::power_wheel::GameIcon(frame, ours)` (our painted icon in the low
  digits) on the wheel's tiles, the squad's wheel, the lock marker and the arm's badges; the host draws the frame from the
  player's own game-art cache through core/gfx (`power_icons::GamePicture(frame, game)`: each game's movie file and sprite; a
  layer the game draws translucent is lifted to opaque first, alpha times 1/0.54, since the hologram keeps only bright strokes:
  ME2's Cryo Blast and Cryo Ammo snowflakes at 55% had vanished, and ME1's frames 31, 32 and 38 gained their faint layers),
  **ours** (that power's painted one, not the generic) while the cache is missing (looked for again every 5 s: a first run writes
  it a few seconds into the first level, game/GameArt, ME2's one movie since 2026-12-02) and where the game's frame draws
  nothing. ME2's sprite is only partly filled: frames 1-4, 6-8, 10-19, 23, 29-31, 33-34 and 36-40 are empty (ME1's slots ME2
  doesn't use: its ShieldBoost, Icon 12, and Carnage, Icon 16, land there, neither in a class's table, tools/qa-combos'
  classes.json, so ours would stand in), and 67-73 (Phase Shift, Toxic
  Rounds, Concussive Rounds, Implant Overdrive, Krogan Regeneration, Overcharge, Detonation Drone) hold nothing in the shipped
  movie (only a label and `stop()`; no DLC replaces the movie): placeholders no power's Icon names (the census: 4 to 67), not a
  core/gfx gap. Our own tiles (the Biotics and Tech tiles, No power) keep ours. ME2's `PC_MainWheel` holds ME1's 39 unchanged
  (unused). **ME3 since 2026-12-21** (the owner: the arm's badges should be "the actual biotic power from the power wheel"; until
  then ME3 had only our small set, so Pull and Slam both wore our Lift and Biotic Charge and Shockwave the generic hexagon):
  `GUI_SF_PowerIcons.PowerIcons` in SFXGame.pcc, always loaded, the default of `SFXPowerCustomActionBase.IconResource`; vector art,
  an unexported sprite of 461 labelled frames found by its labels as ME2's, the power's `Icon` - 1 its frame (Pull 43, Slam 46: the
  frame labelled Crush, Shockwave 50, Biotic Charge 65; `GameFrameOf`, logged once per power: `power wheel: <name> (...): Icon N
  in GFxMovieInfo GUI_SF_PowerIcons.PowerIcons -> the game's icon, frame N-1`). By the census all 76 power classes with an Icon in
  this movie draw something. Five DLC powers name a movie of their own and keep ours: StimPack, Dominate, NyreenBubbleShield,
  AriaLash, BioticFlare. Checked offline (`mevr-power-wheel-preview`'s `me3-vanguard-game.png` and `me3-game-icons.png`;
  `mevr-vfx-preview ... --icon-game LE3 --icons 5200,5500,7400,5900`), with the movie from `mevr-rig movie`; not yet in the game.
  The wheels also have a two-level bloom (`plugin/Glow`, its own device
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
  Singularity, Throw, Pull, Barrier, Slam); `mevr powerwheel biotics`, `biotic <gesture>`. **Tech by gesture** (the owner,
  2026-12-01: "the same approach that we use with biotics now to be applied for tech"; research/88 section 15; on by default:
  `[PowerWheel] tech`): a Tech tile after Biotics, the same motions casting the tech powers by what the hand does (push Overload,
  punch Incinerate or ME1's Sabotage, pull Energy Drain or ME1's AI Hacking, yank AI Hacking or ME3's Sabotage, lift a Combat
  Drone, fist lift Cryo Blast, slam a Sentry Turret, Decoy or ME1's Damping, the chest Tech Armor, Defense Matrix or Shield
  Boost; `techLift` ... `techFistSlam`, `vr::biotics::Kind::Tech`); one tile equipped at a time (`gBioKind`), the card says TECH,
  the hand glows the omni-tool's orange (`vfx::TechPalette`); `mevr powerwheel tech`. **The arm, the new design** (research/106
  v2; the owner, 2026-12-02, in the headset: "keep everything about the new design. It looks great", and "when we turn off biotic,
  we should not be seeing the biotic left arm"): while a gesture tile is equipped and Shepard is on foot with the left hand
  tracked, `game/ArmFxProbe` draws the shell of what Shepard wears (`%LOCALAPPDATA%\MEVR\rig\<GAME>\shells`, `mevr-rig shell-all`,
  built for players by MEVR Setup since 2026-12-03, at every install, update and Repair whatever the moving bodies did since
  2026-12-06, docs/systems/installer-and-release.md; ME1, ME2 and ME3, ME3's seen on the fake headset 2026-12-03: research/106 "ME3's arm") as the biotic skin: the emblems in a line down the arm (`[PowerWheel] armEmblems = new`, kSkinBands) and
  the strands round it (`armEnergy = new`, kSkinSwirl), or with the Tech tile the game's omni-tool on the forearm and the same
  emblems in its orange; no tile, the arm as it is. game/PowerWheel asks for the layers each tick (`ArmMeters::shellLayers`, 0
  unless `TickBiotics` asks; `arm::Choose` in core/vr/ArmOverlay, unit-tested). `armEmblems = old` and `armEnergy = old|both` bring
  back the first overlay's floating badges and its energy by the gaze (below); where no shell fits what Shepard wears
  (`arm_fx_probe::PlayerArmReady`), the first overlay stands in. `mevr powerwheel arm [emblems new|old|off|default] [energy
  new|old|both|off|default]` (the session's; the status says what draws). Log `armfx shell: the player's arm drawn (layers N)` /
  `put away`. The console's `mevr armfx shell on ...` test still wins over it. **The first overlay** (the owner's
  concept art, 2026-12-01; research/88 section 16; `[PowerWheel] armOverlay`, the master switch of both, on by default since the
  owner's "We need to turn them on by default" of 2026-12-02, which meant the new design; `armLookDeg`): with a gesture tile equipped, looking
  at the left forearm brings a badge per gesture's power onto the arm (icon, the game's seconds to run, an arc filling; the open
  hand's motions on the forearm, the fist's on the hand; each counts down on its own on every game, ME2 and ME3 since their
individual cooldowns below) and wraps the arm in its energy (points
  of light, veins flowing to the fingertips, crackling arcs, wisps: `vfx::EvaluateHand`'s `arm`; faded in over the forearm's
  first half since the owner's 2026-12-02 "it stops at my elbow pretty harshly", nothing full-strength at the elbow); the focus brings the energy
  alone (`core/vr/ArmOverlay`, host `ArmLayer`/`DrawArm` on the `powerarm` canvas, `pw::View::arm`). **The gestures' marks**
(the owner, 2026-12-20: one gesture per power, and "a non intrusive visual to map the gesture to the power icon on the arm";
`[PowerWheel] armGestureMarks`, on by default): beside each new-design badge, on its free side (the arc and count are on the
other), a faint animated trace in the badge's own colour, fainter while its power cools: a head travels 2.6 cm the way the hand
moves in the room, with a short tail, then fades (1.1 s of every 2.2 s, every badge together: `vfx::MarkTravel`). Up a lift, down a
slam, along the forearm toward the hand a push, back toward the elbow a pull; the head a small ring for the open hand, a filled
dot (rings inside rings, facing the eye) for a fist; the shield's a ring swelling in place. The first version (2026-12-20) was
still chevrons pointing the same ways; the owner found the directions confusing (seen from above, every way turned into a
diagonal) and chose the moving trace on 2026-12-21 (`vfx::ArmGestureMark`, `AppendGestureMark` in core/vr/VfxDash, unit-tested in
ArmShellTests; the offline loop in the local `concept/arm-gesture-marks/trace.gif`). Each band's gesture travels in
`ArmShellHeader::gesture` (HostServices v59; a v58 host gets v58's header and draws no marks; a v59 host takes both sizes,
`ReadArmShellHeader`). Offline: `mevr-vfx-preview --arm <dump> ... --layers 24 --meters 1,0.5,1,1 --gestures 3,5,7,9`. **The hand glows with the focus, the
  wrist's ring is the timer** (the owner, 2026-11-23; research/88 section 8): an ember while the powers cool, full when ready, a
  flare and a left-hand tick when ready again (`biotics::StepLook`), a ring of light round the wrist (a segment per gesture; one
  ring for ME2's and ME3's shared cooldown only with `individualCooldowns = 0`), drawn by our renderer on the drawn hand's bones (`vfx::EvaluateHand`, HostServices v46
  `setVfxHand`, `game/PowerVfx` publishes; ME2 now, ME1 and ME3 with their `EyeEffects` seam). **Let go like a ball, and a feel
  per gesture** (the owner, 2026-11-26; research/88 section 13): a motion still casts when the trigger (or a fist with it) was
  held as it began (0.1 s at least) and let go at most `bioticFocusGraceS` 0.25 s before it is recognized (a push is recognized
  0-40 ms past its half-way point); the detectors report a wind-up (`Step::building`, `progress`; the push's `pw::Push::progress`)
  and `core/vr/BioticHaptics` plays each gesture its own hum as it builds (only when its power would cast), snap as it casts and
  thump as the game's power leaves the hand (ME1's ReleasePower, the sequels' projectile within 4 m:
  `power_vfx::PlayerProjectileSpawns`), with a click for the focus and a heavier one for the fist (`bioticHaptics`; HostServices
  `hapticPulseHz`/`hapticContinuous`, no host change; what each runtime and controller renders of them, and a PCM path for
  Link: research/105); logs `... counted though the trigger was let go`, `... wound up to N% ... not cast`. Logs `power wheel:`; snapshot `"mod"."powerWheel"`, layers `powerwheel`, `powerhint`, `powerlock`.

## Individual cooldowns on ME2 and ME3

- **Each of the player's powers recharges on its own, as on ME1** (the owner, 2026-12-02: "fully adopt the idea of individual
  cooldowns like Mass Effect 1 has", Shepard only; [research/107](../../research/107-individual-power-cooldowns.md),
  `game/SequelCooldowns`, `core/vr/CooldownSharing`, docs/trilogy-plan.md T44). Casting one starts only that power's recharge,
  its own length as the game computes it (rank, evolutions, research, difficulty, ME3's weight); the others stay ready. The
  squad keeps the game's shared cooldown (no setting, no code for it). `[PowerWheel] individualCooldowns = 1` (default; 0 the
  game's shared cooldown; ME1 ignores it). No cooldown value is written: only the per-power bit both games use themselves to
  choose between their shared and their per-power path (the path their enemies, ME2's melee and ME3's grenades, ammo powers
  and Unity already take). Nothing is saved; with the mod off the next load is vanilla.
- **ME2:** `SFXPower.UsesSharedCooldown` is cleared, each tick, on every instance in the player's `SFXPowerManager.Powers`
  (evolved ones included: the game keeps them in that list); the natives then route each power's cooldown to its own `BioPower`
  timer, which the engine ticks for every pawn. A load or an evolution makes new instances with the class default: cleared the
  next tick (log `cooldowns: each recharges on its own (SFXPower.UsesSharedCooldown cleared on N of the player's powers): ...`).
  Turned off (or the mod unloading), the bits are set back. The wheel's total is then the `OldPower`'s
  `BioPower.GetTotalCooldownTime` (the length the cast stored), not `SFXPower.GetTotalCooldownTime` (the unadjusted base:
  research/107 section 4.2): `sequel_powers::TotalSeconds`.
- **ME3:** `SFXPowerManager.SetSharedCooldown`, the one script function that copies the cast power's length into every shared
  power, is bracketed (a CallFunction scoped handler, as `game/ZoomedShots`; the caller is the calling frame's Object,
  `engine::call_function::ScopedCallerObject`): for that call only, when the manager is the player's and the caller one of its
  shared powers, the others' bits are cleared (journalled `SequelCooldowns.UsesSharedCooldown (one call)`) so the game's loop
  writes the caller alone, and set back in the hook's `__finally`. A reset (`SetSharedCooldown(0.0)`: Throw's evolution 3, the
  Sentinel passive's chance) is made again with every bit as the game has it (every power ready, as the game means); the
  caller's own refund (`SFXPowerCustomAction.ResetPowerCooldown`, by the calling frame's function: a Biotic Charge that couldn't
  move, the no-cooldown evolutions) stays the caller's alone. Every other reader of the bit (Cloak broken by any other cast,
  Adrenaline Rush's evolution 5, the squad's AI, the game's HUD) sees the game's own value. Adrenaline Rush and Marksman lock
  only themselves during their effect (1000 s), so the others can be cast then. Log `cooldowns: <power> recharges on its own:
  N s (SFXPowerManager.SetSharedCooldown narrowed: M other powers kept)`. The CallFunction hook goes in for it
  (`WantsScriptHook`).
- **What it changes in the mod:** the wrist's ring and the "ready again" tick go per gesture (`look.shared =
  !sequel_cooldowns::Individual()`); the wheel's tiles, the lock's ready marker, the gesture refusals and the arm's badges were
  already per power.
- **Console:** `mevr cooldowns [status|on|off|auto]` (status: per learned player power its bit, remaining and total; ME2 also
  its BioPower's own timer and the manager's shared one; ME3 the bracket's counts: calls, narrowed, as the game makes them,
  resets, refunds, and the last caller). On and off override the setting for the session.
- **Seen on the fake headset** (2026-12-02, research/107 section 7.3; `tools/le2-halcyon-run/cooldowns.ps1`, specs
  `le2-adept-cooldowns`, `le3-adept-cooldowns`, `le3-sentinel-cooldowns`): ME2's Adept, Shockwave cooling 6 s while Singularity
  cast at once with its own 4.5 s, the manager's shared timer 0; ME3's Adept and Sentinel, Warp cooling 10 s while Throw cast at
  once with its own 5 s (the weight's lengths), a grenade untouched; with `off` both games gave every shared power the caster's
  length again. Not seen: a reset, a refund, Tech Armor's or Cloak's own call (the armor never applied from the console's chest
  gesture), the headset.

## "I am a biotic god" mode

Off by default, the same on ME1, ME2 and ME3, the player only (research/120, `src/core/vr/BioticGod`, `src/game/BioticGod`; the
owner, 2026-12-05). The switch: the main menu's Controls > Combat > **I am a biotic god**, `[BioticGod] on = 1`, or `mevr bioticgod
on` (this session). It applies four effects, each one `vr::biotic_god::Effect` with a per-game adapter, every value put back when the
mode goes off, at a level change and at the mod's unload:

- **Cooldowns:** the player's biotic powers recharge `cooldownSpeed` (4) times as fast: each tick the mode takes (speed - 1) more of
  what the game counted down (ME1 `BioPower.m_fCooldownRemaining`; ME2 the power's own BioPower with individual cooldowns on; ME3
  `CurrentCooldownTime`). Biotic by the game's own category (EBioCapMode BIOTICS), the power wheel's table where the game gives none,
  `extraPowers` / `excludePowers` over both. ME2's Dominate is COMBAT (not sped unless listed).
- **Aim error:** the held weapon's aim error times `aimErrorScale` (0) for the kinds in `weapons` (pistol, shotgun), after
  game/Sights' rewrite of the same function.
- **Pellets:** a held shotgun's PelletSpread times `pelletSpreadScale` (0.5), back when it's put away.
- **Barrier:** times `barrierScale` (3): ME1 KF_Barrier's shield amount, ME2 the Barrier's ShieldValue, ME3 its damage reduction
  (capped at `barrierReductionMax`, 0.9). A Barrier already up keeps what it was cast with.

| Key (`[BioticGod]`) | Default | Range |
|---|---|---|
| `on` | 0 | 0, 1 |
| `cooldownSpeed` | 4 | 1..20 |
| `aimErrorScale` | 0 | 0..1 |
| `pelletSpreadScale` | 0.5 | 0..1 |
| `barrierScale` | 3 | 1..10 |
| `barrierReductionMax` | 0.9 | 0.15..0.95 (ME3) |
| `weapons` | pistol, shotgun | pistol, shotgun, rifle, sniper, smg, none |
| `extraPowers`, `excludePowers` | none | power names or classes |

Re-read once a second; clamped; logged once per change as `biotic god: on 1, cooldownSpeed 4, ...`. Console: `mevr bioticgod
[status|on|off|set <key> <value>|clear|help]` (on/off/set are session overrides; status lists each power's verdict and each
effect's counts). Snapshot: `"mod"."bioticGod"`. Adding an effect (one `Effect` + one `Slot` row per game, a `NumberKey` for its
value) or a game (an `#elif` per adapter): research/120 section 6.

## ME2's Biotic Charge: why it refused, and the hit on arrival

`game/BioticCharge` (LE2 only; ME1 has no Charge, ME3's is `game/Le3Powers`; research/86 section 9.10 point 5, research/88
section 14). The owner, 2026-12-02: about 15 Charges at a target the game showed as valid, Shepard saying "no target" each time
but three; and the blast landing a moment after the dash, not as it lands.

- **The game's check** is `SFXPowerScript_BioticCharge.CanStartPower`, and its only answer to a refusal is Shepard's "no target"
  line (`PlayFailedChargeEffects`). In order: the caster is human-controlled; the target is the controller's
  `BioPlayerController.m_oPlayerSelection.m_oCurrentSelectionTarget` (the game's own selection, not the target `ActivatePower`
  was given); hostile (`BioPawn.IsHostile`); `ValidateTarget`: drawn within the last 0.5 s (`Actor.LastRenderTime` against
  `WorldInfo.TimeSeconds`), chargeable (`BioPawn.CanBeBioticCharged`), and one of three landing spots free (short of the target by
  its radius plus 120 units, at it, half-way: `TryMove`); then a `FastTrace` from the camera (`CameraCache.POV.Location`) to the
  target's head or chest. The night's log (2026-12-02, 22:01-22:14) couldn't say which part refused: the mod logged "started"
  whenever `ActivatePower` returned true, and it does whenever the power manager accepts the request. Three of fifteen went
  (19.5, 6.0 and 15.6 m); the refusals came in runs after a success and at 26-29 m.
- **Said, per cast:** handlers after `CanStartPower` (its event and its script calls) and `ValidateTarget` read the check's own
  state and log `biotic charge: the game admitted|refused the Charge at <who> inside our cast's call | N s after our cast's call
  (the lock's target stood in | the game's own selection): <why>`, the why being the first part that failed: no target, not
  hostile, not drawn (with how long ago it was), can't be charged, no place to land, no clear line from the camera (with the
  camera's distance from the eyes, from `FailedLineCheckEnd`), and "the check took X, not the lock's Y" when the selection held
  someone else. A refusal inside the hand wheel's call turns the cast into a refusal (`powerwheel: ... the game refused it:
  <why>`, the refusal buzz) instead of "started".
- **A check that runs late** (the power manager can start it a tick after `ActivatePower`): the hand wheel's push already puts
  the lock's target in the selection for its own call; for 1.5 s after the call a CallFunction scoped handler on
  `Pawn.IsHumanControlled`, entered only from `CanStartPower`, puts it there again for that check and back after
  (journalled `BioticCharge.SelectionTarget`).
- **The hit on arrival** (`[PowerWheel] chargeImpactOnArrival = 1` by default; `0` the game's timing): the game moves Shepard at
  `TeleportDelay` (0.867 s of the caster's slowed clock) and hits at `ImpactDelay` (1.1 to 1.8 s by distance: when its
  projectile, which flies from the cast at the speed that arrives then, reaches the target), so the blast came 0.23 s (point-blank) to
  0.93 s (40 m and more) after the dash put the view there, 0.34 to 0.57 s at the owner's 6 to 20 m. After `StartPhase` (both routes) the mod calls `Actor.SetTimer` on the pawn again for the Charge's
  `Impact` at `TeleportDelay + 0.05` (a second SetTimer on the same function resets it), writes `ImpactDelay` so the projectile
  takes the new time, and shortens the game's slow motion (the newest `SFXGame.TimeDilationCurves` entry, its `TotalTime`) to end
  with it. The damage immunity keeps the game's length. Logs `biotic charge: the hit on arrival: at X s, 0.05 s after the move
  (the game's Y s ...)` and `biotic charge: the hit came X s after the casting phase began (asked ...; the game's own ...)`.
- **Console:** `mevr powerwheel charge` (hooks, checks, refusals by reason, the last verdict), `mevr powerwheel charge impact
  on|off` (the session's override). `mevr powerwheel stats` adds the counts.
- **Seen in the headset** (the owner, 2026-12-02 23:37-23:38, Freedom's Progress's sabotaged mechs; "this looks a lot better
  now"): three Charges by the fist push, each admitted inside the cast's call, the hit 0.872-0.879 s into the casting phase (asked
  0.917 on the caster's clock) where the game's own would have come at 1.315-1.444 s. No refusal came up in that session, so a
  refusal's reason is still to be read from the next one (notes/headset-checklist.md). The fake headset's check: Save 4's drones
  with a Vanguard (`tools/qa-combos/specs/le2-vanguard-charge.json`) refuse as "can't be charged" with `mevr vfx chargedrones off`,
  charge with it on.

## The squad's power wheel at the right hand

- **The right stick click opens the squad's powers at the right hand** (the owner, 2026-12-01: "emulate how we do our own power
  selection wheel and then map that to the right analog stick ... a left side and a right side ... when we click A to target, it
  then closes the squad menu on the right hand"; his answers the same day: the target is "the same as shepards targetting for now",
  and one order per opening). It replaces the game's own power wheel on the click, every game. Rules `core/vr/SquadPowerWheel`
  (unit-tested, `tests/SquadPowerWheelTests.cpp`), the mod's `game/SquadPowerWheel`, the host's drawing in `plugin/PowerWheel`
  (`SquadPowersLayer`, HostServices v51 `setSquadPowerWheel`, on squad placement's canvas `squadwheel`: never up together).
  **Opening:** `game/Holsters`' toggle (`gamepad::PowerHoldFromStickClick`: a tap or a hold opens, the next press closes, a double
  click stays the recenter) asks it open; on foot in VR, a squadmate with a power, combat enabled, nothing else holding the hands
  (the left-hand wheel, the squad's weapon wheel, Y's placement, our menu) it opens at the right palm, fixed in the room, facing
  the eyes, `power_wheel::Place`'s way, but leaning back at least 45 degrees (`squad_power_wheel::Place`, `kMinTiltDeg`; the
  owner, 2026-12-04: "the angle ... is pretty flat, it should be ... slight tilted [as the left hand's is] so the left and right
  hand movement feels more natural": the left hand opens its wheel low, 52-62 degrees in his ME2 session, the right from the
  gun's height, where facing the eyes stood it nearly upright; `mevr squadpowers tilt <deg>` tries another; the opening's log
  says how far it leans); else a buzz and a log line why. **The game pauses** as under the game's own wheel (ME1's
  `SFXGameModePowerWheel.Activated` paused the world: research/55 section 2): `menu_pause::HoldFor`, the main menu's pause (ME1
  `WorldInfo.PauseGame`, ME2 `bPlayersOnly`, ME3 `BioWorldInfo.PauseGame` with its admission), held while it's open.
  **The layout:** the first squadmate's powers down the left side, the second's down the right, each side's name at its top
  corner (`squad_power_wheel::MakeLayout`: a 24-degree gap at the top between the sides, 64 at the bottom where the forearm comes
  in and the light comes from, closing to 12 and 16 as the fuller side goes from four tiles to seven; tiles at most 44 degrees
  apart, centred on their side, each side's as wide as its own spacing allows, the icon and name fitted to the tile; one
  squadmate round the whole wheel). **Two rows** (the owner, 2026-12-01: "when it gets too narrow maybe we consider 2 rows"): a
  side whose tiles would be narrower than 12 degrees each way in one row (six or more powers) takes two staggered rows, outer
  and inner alternating down the side in the band from 150 to 410 canvas pixels, so each tile is about twice as wide and still
  has a direction of its own (the stick picks by direction); the hand picks the tile it is over, the nearest centre past the
  dead zone, kept until another is 1.2 cm nearer (`PickNearest`; in one row the same as by direction). The wheel is 0.42 m wide up
  to four tiles a row and 0.045 m wider for each more (`WidthFor` on the fuller row). Offline look: `mevr-power-wheel-preview`'s
  `squad-*.png` (4 and 3, 7 and 5, 8 and 8, 4 and 8, a refusal, one squadmate).
  **The squadmates' weapons on the same wheel** (the owner, 2026-12-03: "add the weapons selection to the squad power wheel ...
  give it a bit of space so that it doesn't look too compact and for it to be visually a little different"): each side's carried
  weapons (`MemberView.carried`: ME1's quick slots, the sequels' inventory; 0 pistol .. 3 sniper rifle, the sequels' 4 SMG) in a
  band of their own beyond its powers (`MakeLayout(left, right, leftWeapons, rightWeapons)`: the powers' rings drawn at
  `weaponsScale` 0.8 of their canvas pixels on a wheel 1/0.8 as wide, so the powers keep their size in the room; the band 40 px
  past the powers' outer edge, 84 px deep, chips at most 13 degrees a half, centred on their side, top to bottom; one squadmate's
  across the top). The look is apart from the powers': dark smoked glass, thin steel lines, bright corner ticks, our gun
  silhouette (`power_icons` Pistol .. Smg, `pw::WeaponIcon`) over a short name, a steel rail with end dots just inside each
  side's band, no light cone; the weapon in hand edged in the omni-tool's orange with a bar on its outer edge; lit, the powers'
  cyan (`DrawWeaponTile`). The hand reaching out to a weapon lights it (`PickNearest`); **the right stick reaches them by its
  push depth** (the owner, 2026-12-03: "the weapons could also be selected via right analog stick ... so we don't have to
  physically move our hands all the way over"; he chose depth over a trigger toggle or a relayout): part way it picks a power by
  direction, pushed past `stickRim` 0.92 and held there `stickRimHoldS` 0.25 s it reaches out into the weapons beyond, by
  direction among them while pushed past 0.82 (`stickRimRelease`); a quick flick to the rim stays on the powers. Out there it
  stays until the stick comes back in (the owner, 2026-12-04: "if we let go of the right analog stick it will default back ...
  we should require them to move the analog stick 'in' to reset it to allow power selection"): on its way in, a let-go stick
  springing back through the powers' depth, the weapon stays lit, and only inside `stickCentre` 0.25 does the stick go back to
  the powers, the weapon still lit for A (`Input::stickTiles` = the powers' count, `Machine::stickOuter`; `TestWeapons`). **A on a weapon** switches the squadmate to it by the game's own order (`squad_weapons::GiveWeapon` with
  its new `ok`: ME1's `SquadOrderEquipWeapon` then `ApplyTacticalOrders` or `ChangeToQuickSlot`, the sequels'
  `OrderWeaponSwitch`), the pause given back first, one order per opening as with powers; the weapon in hand refuses ("already
  holds it") with the red flash. The left trigger stays the game's own weapon wheel. Console `mevr squadpowers pick n` reaches a
  weapon too (the roster names them `weapon`); log `squad power wheel: ordered the squad's power wheel's Shotgun for Garrus: ...`;
  snapshot tiles with `"weapon"`, `"type"`, `"inHand"`. Offline: `squad-weapons*.png`.
  **Its light comes from an omni-tool watch on the right wrist** (the owner, 2026-12-03: "the power source where the light
  emanates (like the omni tool) needs to look like it's coming from an omni wrist watch to have the same UX"; then, of a first
  watch drawn as an overlay quad: "it won't ever look cohesive. We did a lot of work on the biotic effects on the left hand, and
  you should be able to borrow from that"). The watch is the right arm's shell lit, as the left arm's skin is (research/106):
  `mevr-rig shell-all <BioGame> --side right` cuts `<mesh>.right.shell.bin` beside the left's (tools/rig/README.md); while the
  wheel is open game/ArmFxProbe's `TickWatch` loads the pieces of what Shepard wears, poses them with the body's SpaceBases and
  sends the forearm's far half and the hand (along 0.45-1.30) with `kShellRight` and `kSkinWatch` (HostServices v52 setArmShell,
  the host's second slot); the back of the hand from the rest pose (`dorsal`, the left's cross product turned for the mirror),
  checked once against the right grip's +X. The host (plugin/Vfx) draws `vfx::AppendWatch` in the eyes with the arm's other
  effects: the omni-tool's orange (`TechPalette`) lighting Shepard's own armour round the forearm's end (`kWatchFrom` 0.80 to
  `kWatchTo` 0.96 along the arm) in 14 cells round the arm with a bright ring at each edge and a sweep running round, a lit face
  on the back of the wrist (`kWatchFace` 0.88) and a hot emitter 1.2 cm over it with a halo and real light on what is round it;
  the armour's plate lines through the band glow. It powers up round the arm from the face as the wheel opens (0.25 s) and its
  face flashes at each new pick (`WatchLook`; `TestWatch`). The wheel's light leaves from that emitter where the eyes see it on
  the wheel (`host::vfx::WatchEmitter`, `SeenInPlane`, the left wheel's way with the omni-tool's display); with no right-arm
  shell for the armour (ME3 for now), from the back of Shepard's drawn right wrist (`hud_pieces::Pieces::rightArmValid`, 3 cm up
  the forearm and 3.5 cm out), else the back of the right controller, else the console's hand, else the gap. The wheel itself is
  where it always was: at the right palm, picked by reaching or by the right stick; `mevr squadpowers open` from the console puts
  it 0.40 m ahead of the eyes instead (no tracked hand), so console shots show it centred. Logs `armfx watch: ...` (the shell
  sent, the back's sign), `vfx: the omni-tool watch on the right arm's shell: drawn (...)`, `squad power wheel: its light comes
  from the omni-tool watch on the right arm's armour`. The roster is each game's own (`power_wheel::SquadRoster`: ME1's behaviour's `m_powers`, trained, the power table's
  under a henchman suffix too, else left off with a log line; ME2's power manager with its evolved instances, an ammo power not
  dimmed for Shepard's gun; ME3's native powers), read every 0.25 s while open; the look is the power wheel's (dim when the game
  won't let it be used, each power's cooldown filling its tile from the bottom; the game is paused under the wheel, so it shows
  where each stood at the opening). **Picking:** the right hand's travel from the centre (2.5 cm dead zone, 6 degrees to
  change) or the right stick pushed past half picks, a tick in the right hand. **The target is Shepard's targeting, lent**
  (`power_wheel::Lend`/`TickLent`): the left hand pointing (raised `lockReachM` ahead of the eyes), else the automatic pick by
  the hand and the gaze, never the gun's target (the owner, 2026-12-01: the right hand holding the gun is picking the tile, so
  its barrel points wherever the tile is; `lockGunDeg` 0 for the lent lock and the seek); with the arm down the head's ray stands in for the hand's (a place power at
  Shepard's feet otherwise), and the seek takes the gaze too; the marker (`powerlock`) shows the squadmate's power's icon and
  readiness; nothing of Shepard's is pushed, gestured or cast meanwhile (`TickLock` stands down while it's open). **A orders it**
  (`gamepad::Options::squadPowers`, `kFlagSquadPowers`: A pressed while it's open and the right stick are kept from the game,
  game/comfort doesn't turn): enabled and not cooling down, an aimed power takes what the marker shows (`TakeLentAim`: the locked
  enemy, else the sought one, else a place power's spot; none: refused), the game runs again and `squad_orders::GivePower` sends
  each game's own order (ME1: the member's `BioAiController.AddUsePower` with the target, `[SquadOrders] powerRoute` without one;
  ME2: `HenchmanOrderUsePower` then `OnPowerOrdered`; ME3: `SquadOrderUsePower` with the target), a pulse, the wheel closes. A
  refusal keeps it open: the lit tile's outline flashes red, a soft buzz, the log says why. The click again, our menu, a
  conversation or leaving foot closes it with nothing ordered. Console: `mevr squadpowers [open|close|hand x y|pick n|stick x
  y|a|tilt deg|roster|status]` (no controllers needed; `roster` names every power on each squadmate and why it is on the wheel or not,
  and the log carries it when the wheel finds nobody); logs `squad power wheel:`, `power wheel: Shepard's targeting lent to the
  squad's ...`, `squad orders: ... by the squad's power wheel`; snapshot `"mod"."squadPowerWheel"`, `"mod"."powerWheel"."lent"`,
  `"mod"."menuPause"."heldBySquadPowerWheel"`. A moment without the head-tracked view (up to 0.75 s) doesn't close it: the host's
  first drawing of the power wheels builds their fonts and glow in one long frame (272 ms on ME2).
  **Seen on the fake headset, 2026-12-01.** ME2's Save 4 (session `20261201-110149-697-LE2-squadpowers`): the wheel opened with
  Jacob's Pull and Incendiary Ammo down the left side and Miranda's Warp and Overload down the right, the game paused (`menu
  pause: original world pause captured`), drawn at the hand; the lent targeting locked a drone from the level's factory 10 m ahead
  (3.4 degrees off the head's ray, no controllers), the marker on it with Pull's icon; A sent Jacob's Pull at it
  (`HenchmanOrderUsePower queued it on the AI, OnPowerOrdered sent`), the pause given back first, the wheel closed; 5 s later
  Jacob's Pull (and his shared cooldown) cooled at 44%, Miranda's untouched: the cast. ME1 at UNC20 (sessions
  `2026-12-01_10-44-00-squadpowers`, `..._10-48-47-squadpowers2`): only Ashley, every power of hers untrained there (m_nEnabled
  0, IsEnabled false), so the wheel refused to open with the roster in the log; a henchman's Carnage is `BW_Carnage_NPC`
  (aliased). Not seen: ME1 or ME3 with a trained squad, an ME1 order (`AddUsePower` with a target is [verify]), tracked
  hands, the headset (notes/headset-checklist.md).

## The power VFX

- **The power VFX** (T59, [research/86](../../research/86-powers-and-vfx.md) sections 7-9; the owner, 2026-11-23: our own renderer for
  what the player casts, host-led, a modern blend true to Mass Effect, the owner's Jupiter's Stone work as MIT): the first kit is
  Biotic Charge's dash, `core/vr/VfxDash` (stateless: a frame is a function of the time and the dash; unit-tested),
  `plugin/VfxDraw` (D3D11: an RGBA16F effect buffer, an RG16F distortion buffer, a five-level bloom, the effect's light on the room
  from the eye's depth, a composite that never passes white), offline `mevr-vfx-preview <folder> [--distort uv] [--bloom k]`. In every
  game's eyes through `plugin/Vfx` at the seam `MevrSeams::EyeEffects` (ME2's and ME3's after each head-tracked stereo eye's copy;
  ME1's at its submit, its Stereo 2 pair kept acquired while `EyeEffectsWanted`, since its pose tag is chosen after the copies:
  research/86 section 9.12; never the 3D or a head-locked screen; with the pose and FOV the eye is submitted with; its own device
  context state; shaders compiled on a worker), fed by `game/PowerVfx` (HostServices v45 `setVfx`, the charge
  script seen through `BioPowerScript.StartPhase`, its clock the caster's: the world's `TimeSeconds` times its `CustomTimeDilation`;
  `[Vfx] dash = 1` by default since 2026-12-03 (the owner: "turn it on by default"), `mevr vfx feed on|off` live). `mevr vfx dash <m> [at <game s> [holdS]]
  [stay]` tests it without the power (the pawn moved to B at TeleportDelay unless held or `stay`); `[Vfx] on`, `bloom`, `distortUv`,
  `roomLight`. The eyes' depth comes from the depth layer's capture, which runs capture-only for the VFX where the layer is off (the
  taps copy only while a dash is fresh; hooked at attach only with `[Vfx] dash = 1` or `[Stereo] submitDepth = 1`; not on ME1). Under Hybrid stereo each eye reads its own render's depth (`alternate_eye::
  eyeDepthPasses`, research/78 "The effects' depth under the hybrid"). Before f51d0e56 the warped eye read the other eye's,
  which lit the off hand and put hand-shaped light on the floor. The landing is a partial burst at the game's ImpactDelay on the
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
  there for its `ActivatePower` call (and `game/BioticCharge` for a check that runs later, and says why one refused: the section
  above); drones refuse it (`mevr vfx chargedrones on` for tests on Save 4). Logs `vfx:`, `power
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
