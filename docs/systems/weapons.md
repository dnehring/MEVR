<!-- SPDX-License-Identifier: MIT -->
# Weapons

Grenades and melee, the aim's camera, holsters, the vent, sights and scopes. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Physical grenades and melee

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
  **The reach** (`meleeReachM` 2.0, `meleeConeDeg` 75, every game): from the nearer of the player's head and the pawn to the
  enemy's collision surface (`ik::throwing::MeleeReachMeters`), the cone from the pawn along the body's front. Until 2026-12-20 it
  was pawn centre to enemy centre, and ME3's prologue husk stood at arm's length in the headset at 2.2-2.6 m by that measure: every
  biotic punch was refused (`no enemy within 2.0 m`). ME3's heavy melee then hits the game's own sync partner
  (`GetVictimPawn`: within 5 m and in front of the pawn; `MaximumImpactTargets` 1), so the game decides the hit as before.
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
- **ME3's fist: an instant strike and the hand's look** (the owner, 2026-12-03: "an instant strike so that it feels like it's
  actually coming from our arm"; research/le3-melee-audit.md "The instant strike"). With the weapon away the right fist's stroke
  starts the class's heavy melee (custom action 58, as before), then at once calls that action's own `MeleeImpact` (the game's
  damage, force, radius, cone and impact effects from the class's melee passive power) and ends the action the way the game's
  Kismet interrupt does (`BioPawn.InterruptCustomAction` with `bHACKStopCustomActionInstantly` set around it): no lunge, no
  melee camera, no authored swing. `[Throwables] meleeInstant` (1; 0 the game's own action). While the fist is made in ordinary
  play the right hand shows the class's look (`meleeHandLook`, 1): the biotic hand for Adepts and Vanguards (the heavy action's
  class, else the pawn's), an orange omni-blade off the back of the forearm for the others (`vfx::HandLook::OmniBlade`,
  `EvaluateOmniBlade`), drawn out as the fist closes, flaring at the strike. The host keeps one hand event per side
  (`HandEvent::side`: the left's biotics, the right's melee; the event grew, so host and mod must match). Logs `melee: instant
  strike: <action> (biotic|omni-blade), impact dealt, ended at once`; `vfx: the right hand drawn, the omni-blade`.
- **ME3's melee with the gun drawn lands at once too** (the owner, 2026-12-03): either hand's stroke still asks
  `SFXGameModeDefault.TryMelee`, which starts the weapon's light action (75/78, `SFXCustomAction_PlayerMeleeBase`); with
  `meleeInstant` its own `MeleeImpact` follows at once and the same instant interrupt ends it, so every stroke is the chain's first
  and none lunges. No hand look on the gun's melee. Logs `instant strike: <action> (the weapon's light melee), impact dealt, ...`.
  If the action hasn't started when `TryMelee` returns, the strike is armed and made on the frame it shows (the catch-up, within
  the 0.35 s admission window; log `instant strike caught <n> ms after the request`, or `instant strike dropped: <why>`).
- **The omni-blade's sounds** (ME3, the owner, 2026-12-03; research/le3-melee-audit.md "The omni-blade's sounds"): the game's own
  Wwise events, found by rule among the loaded ones and played at the right hand (`Engine.Actor.PlaySound`): the omni-tool's
  arming as the fist closes, the class's own heavy-melee swing at the instant strike, the omni-tool's end as the hand opens.
  `[Throwables] meleeBladeSound` (1). Log `melee: the omni-blade's sounds for <pawn>: ...` (an event the class doesn't load is
  "not loaded" and skipped; the arming is loaded with the Soldier only).
- **The strike's haptic** (every game's `Strike`): the striking hand gets the start's tick (`StrikeTick`, 140 Hz, 30 ms) where the
  game swings first; where ME3's instant strike dealt its impact in that call and an enemy was in reach, the hit's thump instead
  (`HitThump`, full `hapticAmplitude`, 80 Hz, 70 ms), at the moment of the stroke.

## The level camera, aim assist, the gun kick

- LE1 level camera (`game/view_level`, `core/vr/ViewLevel`, [research/24](../../research/24-view-level.md)):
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

## Body holsters (only holsters draw)

- LE1 body holsters (`game/Holsters`, `core/ik/BodySlots`, research/19): a right-grip squeeze at a
  body slot draws that weapon through `SFXGameModeDefault.SwitchToWeapon` (ProcessEvent). The
  right grip holds the gun (`gripHolds = 1`): let go at its slot to holster (`TryHolster`; while the draw still
  animates, `IsSwitchingWeapons`, the game ignores it, so the holster waits for the switch's end unless the grip
  closes again), elsewhere it goes back after `releaseGrace`; the grip is never RB. **Quick grabs** (research/19 section 14,
  2026-11-26): a squeeze up to `[Holsters] grabBufferS` (0.2 s) after the hand left a slot, or begun that long before it got
  there and still held, takes that slot's gun (`body_slots::Step::buffered`); with nothing in hand a held squeeze reaches
  for as long as it is held (2026-12-01, research/19 "The reach"); a grab's draw is followed until the game
  takes it (`DrawWait`: the click then, not at the call; asked again every 0.1 s while the grip holds it, up to 4 s; ME1 since
  2026-11-26, ME2 and ME3 since lane BETA12, 2026-11-28: each game's own draw asked again, `SwitchWeapon` and ME2's
  `SetActionState(combat)`; a draw that waited logs what held it up, the sequels' pawn's own busy questions; `mevr weapon follow
  on|off` for an A/B, `tools/le2-halcyon-run/draw-follow.ps1`); a cast
  with the weapon away kept the pawn busy 3.6-3.7 s (its finished `BioActivePower` waits a fixed 3 s for casting-animation
  flags no animation clears): game/PowerWheel clears them once it's finished (`mevr powerwheel unarmed finish on|off`); each
  visit's log names the hand's offset from the slot's centre and the grip's peak. **The right stick click toggles the squad's
  power wheel at the right hand** (since 2026-12-01, the owner; docs/systems/powers.md "The squad's power wheel at the right
  hand"; until then it held the game's own power wheel open: `EnterPowerWheel`/`ExitPowerWheel`, the user's rule of 2026-11-05,
  research/19 "Hold only", a toggle since 2026-11-29): `gamepad::PowerHoldFromStickClick`'s toggle asks `squad_power_wheel`
  open and closed, and the click is never RB (`kFlagModPowerHold`), because the game's RB casts the mapped power for any press
  under its 0.3 s; `powerWheel = y/x/b` are still RB (the game's own wheel).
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
  **The gun in the hand from the grab** (the owner's report 2026-11-29-172408-LE2, 2026-12-02): the draw animation moves the gun
  from its holster socket to the right hand only at its `SwapDrawAnim` notify, 0.04-0.06 s in, so the grabbing hand held
  nothing for a few frames. The pawn's own `SwapDrawAnim` (ME2 `BioPawn`, ME3 `SFXPawn_PlayerParty`: `engine::adapter::
  kSwapDrawAnim`) makes that move only while the weapon is in `WeaponEquipping`; `StepSwapAtGrab` calls it once, on the first
  tick of a holster draw (or a draw-follow try) that finds the grabbed family the pawn's weapon and equipping, at most 1 s on.
  The notify's own call later attaches it to the same socket again. `[Holsters] swapAtGrab = 0` gives the animation's time back;
  logs `holsters: the <gun> put in the hand N s after the draw was asked (SwapDrawAnim ...)`. ME1's notify forwards to a native
  (`BioActiveSelectWeapon`, research/38 "Fallback") and isn't called.
  **Aimed from the grab** (the owner, 2026-12-05: "the initial angle is off and then it corrects itself"; every game, game/weapon
  `MeasureGrip`): the gun's grip in the hand (barrel, up, muzzle in the hand bone's axes) was taken only after 5 still ticks, and a
  hand bringing the gun up isn't still, so the first draw of each gun in a level showed it on the empty hand's pose for about a
  second (rifle 1.07 s, sniper 1.16 s in the owner's logs of 2026-12-04), then snapped onto the aim. Two consecutive measurements
  within 3 units and 4 degrees now give a provisional grip at once (about 1 degree off for a hand turning fast); the still
  measurement replaces it and is the one cached for the next draw. Logs `weapon: grip taken from a moving hand (provisional ...)`
  and `weapon: grip settled, N units and N degrees from the provisional one`.
  **That alone didn't show the gun on ME2** (the owner, 2026-12-02: "the pistol didn't seem to work like you described"): Halcyon's
  ME2 first person hid every mesh hanging on Shepard's body (`pawn.Mesh.Attachments`: the guns, in hand or holstered) in its two
  unarmed states (Explore, Explore sprint: `hideWeapon`), and its `ApplyFirstPerson` holds the last real state through the camera's
  ~0.5 s `SFXCameraMode_Interpolate` blend into Combat, so the gun in the hand stayed hidden for that blend. `g_fpDefs` and
  `ApplyMevrBaseline` now keep `hideWeapon` off in every state, as ME1's and ME3's first person do (`src/halcyon/le2`, `[MEVR]`;
  Halcyon's log `the guns on Shepard's body shown ([FirstPerson] S*_hideWeapon)` when an ini had it on).
  **ME2 in a fight** (the owner, 2026-11-18; research/le2-vrik.md "A gun let go in a fight"): TryHolster refuses in combat, so a
  let-go there calls its own last step, `BioPawnBehavior.SetActionState(0)` (`[Holsters] combatHolster = 0`: the refusal); a let-go
  mid-reload, mid-power or mid-transition waits up to 4 s; a draw nobody asked for (the wheels' `Deactivated`, `OnCombatStart`,
  Kismet: native `SetActionState(1)` no hook refuses) is put back at once unless a power runs or a wheel's order waits.
  **The owner's answers of 2026-11-17** (docs/trilogy-plan.md questions 13-15): a grab's draw asks `IsCombatEnabled` first on
  every game, ME1 included, and a refusal is the refusal buzz; ME3's heavy weapon in hand refuses a grab at a slot (a switch
  would throw it away: `body_slots::Input::switchLosesHeld`); on the sequels the right stick click the mod owns never reaches
  the game as R3 (their R3 opens the area map; host-only `gamepad::Options::keepPowerClick`), ME1's R3 still does.
  **The heavy weapon off the back, with both hands** (the owner, 2026-12-03: "both left and right hands to the back and both
  have to do a grip, current weapon wheel is not ideal"; ME2 and ME3, `[Holsters] heavyBackGrab = 1`): reach both hands over
  the shoulders (each hand in its own side's zone: the layout's `shoulderRight` / `shoulderLeft` place, radius 0.04 m larger,
  `body_slots::BackGrabZone`) and squeeze both grips; each hand arms when its grip closes there (or up to 0.3 s before it got
  there), and the draw comes when both arm within 0.5 s of each other (`body_slots::BackGrab`, tests/HeavyBackGrabTests.cpp).
  The draw is a slot draw's (`DrawHeavy`: `IsCombatEnabled` first, `SwitchWeapon(heavy)`, ME2's `SetActionState(combat)`),
  followed until the game takes it (`FollowHeavyWait`), both hands clicking. While both hands are back there with a heavy weapon
  carried and not out, the pair owns the grips (`Input::claimed`): the rifle's and the sniper's shoulder slots draw nothing,
  nor the left hand's slot (`FreeHandSlot`); a rifle the right hand began to draw a moment before the left got there is
  overridden by the heavy weapon. The right grip then holds it as any gun: on ME2 a let-go puts it away (`StepHeavyLetGo`);
  ME3's let-go is heavy loot's (below: at the back on the back, elsewhere it falls). The game's weapon wheel still works. Log `holsters: both
  hands at the back`, snapshot `holsters.heavy`. **The cue** (the owner, same day: "3 triple buzz haptics in a short sequence"):
  as both hands reach the back with a heavy weapon to draw, three short buzzes on both hands, 0.09 s apart (`body_slots::BackCue`,
  `PulseTrain`, `kBackCuePulses`), once per arrival; the shoulder slot's contact buzz is quiet meanwhile. **ME2's tips** say it
  ("override its tutorial tips to indicate picking up and the grip on the back"): LS36's hint (string ref 333755) and the weapon
  wheel's tutorial hints (BIOGame.ini's TutorialWeaponWheelHint 338686 and TutorialWeaponEquipHint 338688) are shown, hints off
  or on, with our text: `game/TutorialHints` tells them apart by `ShowHint`'s `srDefaultText` and replaces the two strings
  `ShowHint` reads (`SFXGame.GetSimpleString`'s returns). LS36's gate is `BioSeqAct_GetEquippedWeapon` → Heavy Weapon, polled,
  so the back grab passes it as the wheel does. Unchecked in a game or headset (notes/headset-checklist.md).
  **ME3's heavy weapon as loot (the owner, 2026-12-03; built the same day, `game/HeavyLoot`, rules `core/ik/HeavyLoot`,
  tests/HeavyLootTests.cpp, `[Holsters] heavyLoot = 1`, ME3 only):** "they would want to have their heavy on their back and then
  at a moment they would then pull their heavy out to use it, and if they wanted to swap it, they would actually just drop the
  heavy", falling in the world, never through the floor or into props, so it can be picked up again. ME2 is unchanged: its
  heavy weapons are a permanent part of the loadout and its let-go keeps them (seen by the owner the same day). **The game's
  rule** (SFXGame.pcc, read offline with conversation-scan): `SFXHeavyWeapon.PutDownWeapon` throws the weapon away when it is
  out of ammo, `gameconfig.DropHeavyWeaponOnHolster`, or `bTossOnWeaponSwitch` in single player, and otherwise does nothing (no
  put-down state: clearing the flag would leave a switch stuck), and `BioPlayerController.SwitchWeapon` calls it on the heavy
  weapon in hand after every switch, even one TO it (a heavy weapon drawn from an empty hand would be thrown at once). A carried
  heavy weapon is loadout group 5 (`SFXEngine.PlayerLoadoutGroups` / `PlayerLoadoutWeapons`, saved by `SFXSaveGame.SavePlayer`).
  **Kept:** an answer handler on `PutDownWeapon` skips it for the player's heavy weapon: a switch to it (always, setting or not),
  else the switch is made next tick by the game's immediate one, `BioPawn.SetWeaponImmediately` (the target from
  `SwitchWeapon`'s `oWpn`, else the inventory's `PendingWeapon`; none: on the back); an empty one is still thrown away. So a
  slot's grab no longer refuses with a heavy weapon in hand (`switchLosesHeld` only with heavyLoot off). **Let go**
  (`heavy_loot::LetGo`): only a weapon the grip held; the grip opened with the right hand in its back zone (the back grab's
  zone) puts it on the back (`SetWeaponImmediately(None)`); anywhere else it falls: `BioPawn.TossWeapon(weapon, the hand's
  velocity over the last 0.1 s, at most 5 m/s)`, the game's `SFXDroppedPickup` moved to the hand (or just before the first
  wall on the line from the eyes) in `SetPickupMesh`'s post-handler, then `SFXPawn_Player.UpdatePlayerLoadoutInfo`; never under
  the trigger (it waits). The game's own draw of another weapon after the toss (`RemoveFromInventory`'s
  `ClientSwitchToBestWeapon`) is put away within 2 s unless the grip is closed. **Kept reachable:** the pickup's and its
  weapon's `LifeSpan` held at 0 (`DropFrom` sets both); once it lands (`heavy_loot::Settle`), more than 1 m under the floor it
  fell from, still falling after 4 s, or at rest over 1.9 m above that floor, it is set down 0.5 m in front of the player, at
  most twice. The game's own toss of a heavy weapon (a pick up's swap, `GiveWeaponToPlayer`) is watched the same way. **Picked
  up:** a new right squeeze within 0.55 m of a watched pickup, or of the game's current use target when that is a heavy
  weapon (`SFXDroppedPickup` or the level's `SFXWeaponFactory`), is the game's own use (`BioPlayerController.TryUse`) and
  claims the squeeze (no slot acts); the game's A still works. Haptics: the holster click at a stow or a drop, the draw click
  at a pick up, the refusal when the game says no. Log `heavy loot:`, snapshot `holsters.heavyLoot`. Check:
  `tools/make-heavy-loot-recording.py` (draw, stow, draw, drop, pick up, stow) on `tools/qa-combos/specs/le3-heavy-loot.json`
  (the spec adds the grenade launcher to the save's carried list; if the game doesn't make it, `mevr give
  SFXGameContent.SFXWeapon_Heavy_GrenadeLauncher` loads its class with the game's `SFXEngine.GetSeekFreeObject`). **Run
  2026-12-03 on the fake headset** (BioP_SPDish, a Soldier, twice): drawn by the back grab from the rifle and from nothing,
  stowed at the back, dropped mid-swing (at 0.6-0.7 m/s from the hand, at rest 0.4 s later on the floor 1 m ahead, no rescue),
  picked up by a squeeze 29-32 cm from it (TryUse), stowed again. The run found the back grab drawing six times in 0.1 s from
  the rifle (the game switching before the launcher was in hand let the same squeeze re-arm): `BackGrab` now keeps the pair's
  draw while the weapon is out or on its way (unit-tested); once since.

## The vent

- LE1 vent ([research/45](../../research/45-vent.md), `core/ik/Vent`, `game/Vent`; `[Vent]`; a mechanic change, docs/trilogy-design.md's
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

## The reload (ME2, ME3)

- The sequels reload thermal clips; their reload button (X: `Console_Weapon`, tap `SwapWeaponIfEmpty | TryReload`, hold
  `TrySwapWeapon`) is the hand power wheel's in VR, so `game/Reload` gives the game's own reload two other ways, both through
  `SFXGameModeDefault.TryReload` called by the mod (never a pad press: no tap's weapon swap, no hold), each followed to its end
  (`reload: ... reloaded after 1.50 s`), the game counting the ammo:
  - **B on foot** (`[Reload] bButton = 1`, the owner 2026-11-29: the gun hand's button; it was Y for an hour, then B and Y
    swapped: Y is squad placement's from the left hand, docs/systems/squad.md): B is kept from the game on foot already (its melee
    is the physical stroke, `[Throwables] meleeButton = 0`), so each press is the mod's. A refusal (no gun in the right hand, a
    full magazine, no clips, a reload running) buzzes the right hand. Seen on ME2 2026-11-29 on Y (`lazarus-gates.ps1 -Phases y`,
    the same call): 12/0/51 refused, one shot then 11/1/51 -> 12/0/50, no `TryUsePower`; on B not run (the owner checks it in
    the headset).
  - **An empty magazine reloads itself** once the gun is in the right hand (`[Reload] onEmpty = 1`): the game alone does only at
    a trigger pull; ME2's Lazarus tutorial (LS10) waits for a reload after the first clips (research/le2-tutorial-gates.md).
- The reload by hand (the hip pouch and the receiver, `[Reload] enabled`) stays off until its gesture is redesigned with the
  owner (research/thermal-clips.md; a per-weapon rack like Shepard's own reload, the owner 2026-11-29).
- **The left trigger never casts on the sequels** (2026-12-16): it reaches them as LB (`[Controls] leftTrigger = lb`), whose tap
  is quick power 1; a short pull is now held until the weapon wheel is up (docs/systems/squad.md "Squad weapons and the left
  trigger").

## Gun sights

- **Every gun the sequels have is typed** (2026-12-16; `weapon::RangedType`, `game/Weapon` `DescribeForSupport`): ME2's
  submachine guns by their own base class (`SFXWeapon_AutoPistol_Base`; ME3's is `SFXWeapon_SMG_Base`) and both games' heavy
  weapons (`SFXHeavyWeapon`). Untyped, they had no sight and no calibrated hold. Both borrow the assault rifle's profile
  (`weapon::PresentationProfile`: its calibration, its `[Sights] assaultRifle`); a heavy weapon is two-handed
  (`weapon::TwoHanded`: the shoulder lock), an SMG is not. Log `weapon: ... (SMG)` / `(heavy weapon)`; `mevr weapon smg|heavy`
  draws one; check `tools/le2-halcyon-run/trigger-wheel.ps1`.
- LE1 gun sights ([research/21](../../research/21-sights-and-scopes.md), HostServices v13): a collimated red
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
  is ADS and fully raised at once (the zone in the torso's frame since 2026-12-02, see "The shouldered stock" below), flag `kShouldered` widens the host's dot box to 0.10 m; section 21: raised (`kRaised`) the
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

## The shouldered stock

- **The shoulder is the torso's, not the head's** (the owner, 2026-12-02, ME1's sniper rifle: aiming from the right to the
  left with the body still, "the buttstock would almost go to my chest, and it made aiming the sniper rifle almost completely
  useless"). Every "at the shoulder" test (aimed fire, `support_grip::AtShoulder`; the shouldered sight, game/Sights) measures
  the calibrated zone in `support_grip::ShoulderFrameAt`: the torso's level facing from arm IK (`arm_ik::TorsoYaw`, the head's
  when arm IK isn't turning the torso) from the eyes turned back about a neck 8 cm behind them (`ik::ShoulderFrameOf`). Before,
  the zone turned with the head: 45 degrees of head turn carried it off a grip that stayed on the shoulder and toward the chest.
- **The gun pivots at the shoulder** (`[Controls] shoulderStock = 1`, on, the owner's yes 2026-12-02 to try): with both hands
  on a two-handed gun (assault rifle, shotgun, sniper rifle) and the gun hand's grip in that zone, `support_grip::StockGrip`
  pulls the grip hand_targets gives Shepard's gun hand toward the guided calibration's stock point (`rifleStock`) in the same
  frame (mirrored for a gun in the left hand), eased over 0.15 s (`kStockBlendSeconds`, smoothstep). **The pull is gradual**
  (2026-12-17, research/133: a player's two-handed guns "flipped" as the grip jumped 11-38 cm onto the stock point at the
  zone's edge): `ik::StockPulled` puts the grip on the stock point within 3 cm of it, leaves it alone from 12 cm (the zone's
  tolerance, so the zone switching moves no gun), a smooth monotone curve between. The two-hand aim then
  points the barrel from the shoulder toward the left hand; the right controller only fires. The zone test still reads the real
  controller, so the anchor can't hold itself on. No stock point measured: nothing changes. Log `support grip: the stock on
  the shoulder` / `off the shoulder`. Every game (shared module). Tests: `ShoulderFrameOf` / `ShoulderGrip` / `StockKept` / `StockPulled` in mevr-tests.
- **A shotgun in one hand is held like the pistol** (`[Controls] shotgunOneHanded = 1`; the owner, 2026-12-02: one-handed
  it pitched down, "necessary for biotic builds"). The long guns take the guided calibration's rifle stance, measured
  shouldered with both hands, the right wrist cocked: held out alone, that frame pointed the barrel down. For a shotgun
  `body_calibration::StanceFor` now gives `cal::BlendHold(pistol, rifle, support_grip::Blend())`: the pistol's grip frame,
  sight line and eye relief one-handed, eased onto the rifle's over the support grip's 0.1 s blend as the left hand takes it.
  The gun as drawn, the shot's ray (game/HandAim) and the sight's move all follow it. Needs both stances calibrated (without the
  rifle's the long guns already borrow the pistol's). Test: `BlendHold`.
- **Every long gun in one hand is held like the pistol** (`[Controls] riflesOneHanded = 1`, 2026-12-08; research/126
  section 5, the owner: "one common sight picture ... across all the weapons. So when I draw them, without even having to look
  down the sight, pretty much that reticle would be exactly where I expect it to be"). The assault and sniper rifles now blend
  like the shotgun: drawn, every gun's barrel and sight sit where the pistol's do; the left hand eases it onto the rifle's
  shouldered hold. Before, a rifle drawn in one hand pointed 14-21 degrees off the pistol's line on the owner's four controller
  types (research/126 section 1.3). `riflesOneHanded = 0`: the rifle's hold always.

## The weapon sight picture (fixed grip or calibrated)

[research/126](../../research/126-weapon-sight-picture.md); the menu's Controls > Weapon drawn > **Weapon sight picture**;
`[Controls] sightPicture` = `auto` (default) / `fixed` / `calibrated`; shared core `core/vr/GunHold.hpp` (unit-tested,
`tests/GunHoldTests.cpp`), the mod's `body_calibration::StanceFor` / `FixedGrip` / `FixedPitch`, every game.

- **Fixed grip** (the usual VR-shooter hold): one gun frame for every weapon, in either hand, the barrel a fixed pitch below the
  controller's grip forward with no yaw (`gun_hold::FixedStance`, a turn about the grip's +X, its own mirror for the left hand).
  The gun stays in the hand: no move of its sight onto the eye line (arm IK's `StanceShift`), no sights alignment assist or pull
  to the eye (`game/Sights` turns `assist` off), no calibrated two-hand span (`TwoHanded` nullopt: the two-hand aim points the
  barrel along the line from the rear controller to the front one, "Two hands on the gun" below), no pivot at the stock point (`StockPoint` nullopt; the
  shoulder zone still decides "at the shoulder"). The dot, the scope's picture and the shots' convergence stay.
- **The pitch**: the controller type's default (`gun_hold::DefaultPitch`, keyed by `vr::calibration::ProfileKey`, from the owner's
  natural pistol holds: Touch on Quest 2/3 61, Touch Pro 70, Touch through SteamVR 66, PS VR2's Sense through SteamVR 56; any
  other type the runtime's aim pose plus 15, bounded 20-100) less the **Gun angle** slider (-25..25, positive raises the barrel),
  kept per controller type with the manual offsets as `[ManualCalibration.<key>] gunPitchDeg` in calibration.ini, so a new
  guided calibration never erases it. **Use my pistol calibration** (`cmd('gun_from_pistol')`) sets the Gun angle to the
  calibrated pistol hold's pitch (its sideways turn left out).
- **Auto**: the fixed grip until this controller type has a calibrated pistol stance, then calibrated; a choice in the menu is
  written as made. No controller type known yet (before the host names the interaction profile, and on the fake headset's
  null driver, which names none): the runtime's aim pose as before, so the replayed test runs' guns (one pose for grip and aim)
  still point along the aim; a run with `-CalibrationKey` gets the calibrated holds, and `make-ads-recording.py --grip-pitch`
  tips a replayed grip so a fixed or calibrated gun points ahead. The squad arc keeps the calibrated pointing line whatever the choice (`CalibratedStanceFor`); the Mako's aim
  follows `StanceFor` (the fixed frame under the fixed grip).
- **Logs**: `calibration: weapon sight picture fixed grip: every gun's barrel N degrees below the grip ...` / `calibrated: ...`
  once per change; the menu's `main menu: the Gun angle is +N from the calibrated pistol hold ...`. Snapshot
  `"mod"."calibration"`: `sightPicture`, `fixedGrip`, `gunAngleDeg`, `fixedPitchDeg`, and `stancePitchYawDeg` (the four guns'
  barrel pitch and yaw below the grip as they stand that tick: one value four times is one sight picture).

## Two hands on the gun: one fixed relation, wherever you grab

2026-12-11, a player's note: "in most VR mods and games when you grab the foregrip, the foregrip X/horizontal position snaps
directly to the hand. In this mod, it looks like the hand snaps a bit toward the foregrip, and the foregrip also snaps
towards the hand, so the offset varies every time"; then the owner, in the headset the same day, on the rail below: the hand
"almost slides up and down" while held; grab anywhere and it should go to one fixed place, "what makes the most sense for the
aim". Both sight pictures, every game; `engine/BonePose`'s `ApplySupport` with `ik::TwoHandLineRotation` (core/ik/TwoHand,
unit-tested in `TestSupportZone`).

- **The rule (the owner, 2026-12-24: "Line between controllers"; research/133):** the barrel points along the line from the
  right controller's grip to the left one's (`game/ArmIk`'s `SupportLine` measures it each tick in the hand's axes), eased in
  over the grip's 0.1 s blend, and the drawn left hand goes to the foregrip and stays there while held. The same on every
  grab, and moving the left hand nearer or farther along that line doesn't move the gun. The grips themselves, not Shepard's
  wrists, which sit behind each fist and swing as a controller turns.
- **Calibrated** (the guided calibration's rifle stance, every long gun's hold): the calibrated line between the two grips goes
  onto the line between them now, so in the player's own calibrated pose the gun points as calibrated. The grab still turns it
  there from the one-handed hold, the pistol's (`riflesOneHanded`; 14-25 degrees from the rifle's on the owner's controllers).
- **Grabbing** turns the gun by the angle between the one-handed barrel and the controllers' line, eased in, and letting go
  turns it back; none when the hands already point where the gun does. Controllers nearer than 8 cm define no line: the right
  hand keeps aiming. Without tracked controllers the older rule stands in (the foregrip on the wrists' line).
- **What came before:** until 2026-12-11 a hold captured the line to wherever the left controller took hold
  (`ik::CapturedSpan`: no swing at the grab, but each grab kept its own offset for the hold), and calibrated only within 8 cm of
  the calibrated place. From then to 2026-12-24 (v0.5.4 to v0.5.6) the gun's foregrip went onto the line between the wrists:
  ME1's rifles have it 28-30 degrees off the barrel, so with both hands on it the gun pointed well off the hands and each grab
  threw it there; the calibrated span was measured between other wrist points than the arms use. c44f3eb2 (2026-12-11, replaced) slid the hand's place along the barrel to its distance, which made
  the hand slide up and down the gun as the hands moved.
- **Log:** the support grip's heartbeat names the line: `two-hand aim (the barrel along the controllers' line)`,
  `(the calibrated line)`, or `(the foregrip on the wrists' line)` without tracked controllers; `swing` is the turn.

## The scope capture

- LE1 scope capture ([research/39](../../research/39-scope-capture.md), HostServices v20; **on by default since 2026-11-04**,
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

## ME3's targeting laser (Rannoch's Reaper)

The weapon that marks the Reaper for the fleet at the end of Priority: Rannoch (and on the tower before it):
`SFXWeapon_Heavy_Geth02LaserTarget`, a heavy weapon the level gives. How the fight works, what failed in VR and the checks:
[research/136](../../research/136-me3-reaper-laser.md). `game/TargetLaser` (ME3 only; rules `core/vr/TargetLaser`,
`tests/TargetLaserTests.cpp`), `[TargetLaser]` in settings.ini:

- **The hand aims it** (`handAim = 1`): the weapon's `Tick` marks the middle of the game's view, which VR keeps level, so neither
  hand nor head could reach the Reaper's core. After each such Tick (a handler on both of its callers: the engine, and the firing
  state's own script) the same trace is made along the held gun's line (`hand_aim::GunLine`), and the mark (`PaintLocation`) and
  the drawn beam's end (`BeamEndLocation`, `DotLocation`) go there. With no gun line (controllers lost) the game's mark stays.
- **A little easier** (`easier = 1`, the owner 2026-12-23): the core's radius times `coreScale` 1.5 (12 to 18 m) and the turn rate
  of the Reaper's beam times `turnScale` 0.7 (Normal: 7 and in the last round 5 degrees a second, now 4.9 and 3.5), at every
  difficulty. The lock's time, the beam's speed and its instant death are the game's. Both numbers are script variables of the
  level (`CoreRangeCheck`, and the one linked to each beam action's `TurnLimit`), put back when the laser goes away.
- **It stays in the hand**: a heavy weapon let go falls or goes on the back (above), but the mission can't go on without this one,
  and the game itself marks it as never tossed (`bTossOnWeaponSwitch` false). A let-go leaves it in the hand, and a grab at a slot
  is refused while it is out (`target_laser::Is`, asked by `game/HeavyLoot` and `game/Holsters`).
- Log `target laser:`; `mevr laser [status | aim on|off|auto | easier on|off|auto]`. Check:
  `tools/le2-halcyon-run/reaper-laser.ps1` (the hand against the head, the let-go, the fight).
