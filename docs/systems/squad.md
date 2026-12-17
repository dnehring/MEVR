<!-- SPDX-License-Identifier: MIT -->
# The squad

Squad weapons, squad context and orders, placement by the B arc, the squad's idle looks. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Squad weapons and the left trigger

- Squad weapons, every game ([docs/squad-weapons-design.md](../../docs/squad-weapons-design.md), research/19
  sections 9-11 and 13; since 2026-12-03 also the squad's power wheel on the right stick click, its weapons' band:
  docs/systems/powers.md): **the left trigger is only ever the game's own weapon wheel**, whatever the left hand does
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
  own LB (...)`. **A short pull there opens the wheel too** (2026-12-16): the sequels' LB is
  `Console_WeaponWheelAndQuickPower1`, the wheel from 0.3 s of holding and quick power 1 (`TryUsePower 0`) from a tap, so a
  short pull cast a power. `gamepad::HoldForWheel` (host, `Options::wheelHold`, set on foot by the sequels' bridge) keeps LB
  down from a pull on foot until the game leaves that mode for the wheel, at most 1.5 s; a real pad's LB still taps. Check:
  `tools/le2-halcyon-run/trigger-wheel.ps1` (passed on ME2 and ME3, 2026-12-16). **The left grip never opens it** (since 2026-10-22): it's only the support grip (grab zone: a capsule
  along the gun, `ik::MakeSupportZone`, `[Controls] supportZone`; the foregrip on the line between the hands, docs/systems/weapons.md "Two hands on the gun") and
  grenades. On the sequels `game/SquadWeapons` reads the squad (each henchman's inventory chain) for squad context,
  orders and voice, and `GiveWeapon` switches a squadmate's weapon with `BioPlayerController.OrderWeaponSwitch`
  (`game/Le2SquadWeapons.inc`). `core/vr/SquadMenu` is the shared, unit-tested part (the routing, the pointing, the
  native ring's tables in `squad_menu::wheel`). Settings: `[Squad]` in our settings file. HostServices v11's
  `setSquadMenu` slot is retired (kept for the layout, served null); flag bit 64 too.

## Squad context and orders

- LE1 squad context ([research/54](../../research/54-voice-squad-commands.md), the voice and gesture squad orders' world; `core/vr/SquadContext`, unit-tested; `game/SquadContext`; `[SquadContext]` in `ASI\LE1MEVR.ini`): on foot the mod reads the scene every 0.25 s (the party with powers and cooldowns from `m_powers`, the living hostiles from the pawn list with a type word, the gun's sight-line hit and the gaze selection) and keeps a 4 s history of the head's and the hands' rays; the hostiles are clustered into groups whose E-ids stay through an encounter, each with egocentric words (left/ahead/right, near/mid/far, above/level/below, nearest, leftmost, biggest), "those" is resolved at the word's time from the history, and every order (a gesture, a spoken "name, power", a model's line `G|SR|-|attack|PT1`) becomes one `Action` validated against the scene. **Landmarks** (research/54 "Landmarks", 2026-11-05 evening): the level's own cover (`Engine.CoverLink` slots within `[SquadContext] landmarkRangeM` 25 m, read every 2 s) are `L<id>` lines with the groups' words; "get behind that crate", "take cover behind the wall on the left", "the nearest cover" are a hold at the slot on the cover's far side from the nearest group (`LandmarkPoint`; the rays score cover beside groups, so a look or a point picks one; an attack on cover is refused); every piece is "cover" until the mesh words are learned [verify]; `tests/LandmarkTests.cpp`. **The flat orders by gesture were removed 2026-11-18, every game** (the owner, after ME2's squad walked off on stray left-grip squeezes: "since we have our dedicated system of squad control I don't see why we'd want to support any other method"; the squad moves by the B arc below, voice and `mevr order`; `game/SquadOrders` still reads the left aim ray for the voice orders' "there"; `core/vr/SquadGesture` keeps only the pointer's types and its old tests). What it was: a LEFT grip squeeze that no other feature claimed (away from the gun's support zone, the grenade slot and a hot receiver) points an order with the left aim ray; letting go on an enemy group = attack, on the ground past `followWithinM` = move there, near Shepard, on a squadmate or on nothing = follow; the squadmate pointed at when the squeeze began gets it alone. The one dispatcher turns any validated `Action` into `BioPlayerController.QuickCommandAttackTarget(iSquadMember, pTarget)` / a move = the HOLD formation at the point plus the squadmate's AI `PushMoveToPoint` (since 2026-11-05 evening, the placement's way: `QuickCommandMoveTo` ignores the point in VR, 30 m along the head's facing whatever the controller's `Rotation` says; `holdFormation = 0` keeps the old call), held until it's calm, relieved or "stay there" / `QuickCommandFollowPlayer(iSquadMember)`; powers through `SquadOrderUsePower` + `ApplyTacticalOrders` (or the AI's `AddUsePower`, `powerRoute`). `mevr order ALL|-|-|attack|E1` gives a line through it. **The rule parser** (`core/vr/SquadParser`, unit-tested): a transcript becomes one `Action` per clause in a millisecond (fuzzy present names and their aliases, `squad_context::KnownAliases`: surnames, short forms, ranks, "Vakarian"/"Ash"/"Chief"; words under four letters only said exactly, the roster's power words, everyday order verbs, deictics as `PT n` with word positions, descriptions against the groups' words, AIM/GAZE/OTHER/LAST, corrections, cancels) with a confidence and the unresolved words a model would take over; `mevr say <words>` runs it against the live scene and dispatches (the typed stand-in for speech; below `[SquadOrders] minConfidence` it refuses and says what was unresolved). **Standing orders** (`core/vr/SquadStanding`, unit-tested; `[SquadOrders] standing`): a hold or an attack is kept per squadmate and re-asserted through the game's orders (back to the point when they drift past `holdRadiusM`, the group again every `reassertS`), ends when it's calm (`calmS` after the last hostile near the point and the last combat; then they follow unless "stay there"), when the group is gone, or "until I say so", and is given up with a follow when hurt (`retreatHealth`) or overwhelmed (`overwhelmCount` within 8 m) unless "no matter what"; follow/regroup and "belay that" drop them. A hold is the game's own HOLD formation (`SetMemberHoldPosition` + `SetSquadFollowFormation(HOLD, force, member)`, read back with `GetMemberFormation`; `holdFormation = 0` keeps the re-asserted move), released by the follow order. A retreat (hurt or overwhelmed) is a hold at cover between them and the threat (`core/vr/SquadRetreat`: a point `retreatM` back toward Shepard and away from the hostiles, the nearest `Engine.CoverLink` slot behind them within `coverSearchM`; `retreatToCover = 0` falls back to a follow). The parser also splits clauses at a squadmate's name (a vocative) and knows "target" and "support/cover/back up X" (X's standing target, else her point, else her last target, else her side); an equip dispatches through `squad_weapons::GiveWeapon`, and a weapon named with an order is equipped first ("sniper, those on the bridge"; "your sniper" is the gun, "that sniper" the enemy, 2026-11-09); the recognizer's past tenses and "-ing" forms ("rushed", "switched to", "took them out") match through `Lemmas`/`SameWord`, "yeah"/"mm" are stop words, and the key terms carry the powers' real names (research/54 "The recognizer's spelling", 2026-11-09). **The corpus** (`tests/SquadPhrasings.cpp`, run by `mevr-tests`): 196 lines a player would say, each with the line it must become or the reason it's refused; 173 of 173 orders parse as said, 18 of 18 pieces of talk and impossible orders ("hold fire", "medi-gel") are refused by name, 5 known gaps on record (research/54 "The corpus"); the parser knows phrasal verbs ("take them out"), directions (`Target::Direction`: "go left" is a point 8 m that way, never the group there), the implied owner of a power ("throw them" is Wrex), "stay on him" (attack) against "stay on the bridge" (hold), bare "cover the door" (a hold), two named squadmates (both), talk split into its own clause. LE1's squadmates voice only the follow order (`EBioSoundSetType.GiveCommandFollow`; attack and move sets are UNUSED), so re-asserted orders never chatter. Whether the AI stays put under HOLD, takes the cover slot, and accepts being re-ordered every few seconds, is [verify]. Built, not yet run in the game (the squad index base is [verify]). Log `squad orders:`; snapshot `"mod"."squadOrders"`. `mevr context [word [secondsAgo]]` prints the block; log `squad context:`; snapshot `"mod"."squadContext"`.

## Squad placement by an arc

- **Since 2026-11-29 it is Y and the left hand** (the owner: B and Y swapped, B is the reload on ME2 and ME3 and the medi-gel on
  ME1): read "B" below as Y and "the right hand" as the left (`game/SquadPlace` `kHand`, `controllers.left`). Y is kept from the
  game on foot while placement owns it (`gamepad::Options::modOwnsY`); ME1's own Y (medi-gel, `UseFirstAid`) reaches the game
  from B (`Options::bAsGameY`, each press decided when it goes down; `TestReloadY`). Not run yet: the owner checks it in the
  headset.

- LE1 squad placement by an arc ([research/54](../../research/54-voice-squad-commands.md) "Placement by an arc", 2026-11-05; HostServices v32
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
  (green); **a wall, a step's riser or a ceiling: the throw drops to the floor at its foot** (`sp::DropStart`, 0.3 m off the
  surface, a floor looked for 4 m down; the ribbon runs down the wall to the ring; a safeguard); no floor under it, a steep
  slope or nothing in reach: called off (red; the log line says where it stopped, the normal, the hand's height, the launch
  pitch and which line it left along).
- **The arc leaves along where the hand points, the same on every controller** (2026-12-08, the owner's ME2 report on a PS VR2:
  "the arc for different controllers is not reliable or consistent ... I'm using it in the same way as if it's the Quest
  controller"): `body_calibration::PointingPose` (since 2026-12-11 every left-hand pointer's: the arc, the power wheel's lock
  ray, the voice orders' "there", the squad weapons' hand ray): the guided calibration's pistol line, mirrored to the left grip
  (`vr::calibration::PointingLine`; research/126 Q5: pointing stays calibrated whatever the guns' sight picture), else the
  controller type's default angle (`vr::gun_hold::DefaultPitch`, research/126 section 3.2, without the Gun angle slider), else
  the runtime's aim pose (log `squad place: the arc leaves along ...`). Why: the runtime's aim pose is a fixed guess per runtime, not the hand's pointing. A Quest's Touch and a
  PS VR2 Sense under SteamVR's Touch profile put it exactly alike (44.4 degrees under the grip's forward, (0.007, -0.049,
  -0.083) m from it, in the owner's recordings of 2026-10-23, 11-06 and 12-08), while the hand's own pointing differs per
  controller (his calibrations' pistol line: 61 degrees under the grip on the Quest 3, 54 degrees and 19 to the side on the PS
  VR2). His Y-held stretch on the PS VR2: the aim pose launched at a median +5 degrees (every throw met a building or the gate's
  step, called off, a faint red hairline, so "no arc"); the calibrated line at -7 degrees, and along his gaze (36.5 degrees of
  yaw against the head's 33.8; the aim pose 27.7). Off while `meleeButton = 1`, in the squad's or the power wheel,
  anywhere but on foot (`place = 0` off). The host draws it in a projection layer of its own (galaxy_draw's renderer, over the world).
  `mevr place aim <pitchDeg> [yawDeg] | release` without controllers. Logs `squad place:`; snapshot `"mod"."squadPlace"`, layers
  `squadplace-left`/`-right`.

## The squad's idle looks

- Every game (the owner, 2026-12-05: the squad should feel alive "when there isn't a lot going on. Like the elevator animations in
  me1, where they are looking around"). `game/SquadGaze` on the rules of `core/vr/SquadGaze` (unit-tested,
  `tests/SquadGazeTests.cpp`). On foot (game mode 0), out of conversations and moments in the world, out of a fight (the squad
  context's combat state, or a living hostile within 30 m), with Shepard's weapon away (the squad draws with him and is at ease
  only when he holsters: the owner, 2026-12-05; `mevr weapon away` in a scripted run), each squadmate within `idleGazeRangeM` (15) of the player glances
  about on its own clock, its first glance staggered so heads never turn together: at the player's eyes (1.2-3 s), at another
  squadmate or someone near who is not hostile (a moving person 2.5 times as likely), at a point 3-8 m ahead round the room
  within 70 degrees of its facing, or rests (1.8-5 s each); nothing beyond 100 degrees of its body's facing, the same target
  twice in a row unlikely. **A gaze the player holds** on a squadmate (within 12 degrees of the head, 0.8 s, 6 m) is returned for
  2.5 s, again no sooner than 8 s after.
- Each glance is the game's own look-at chain (eyes, head, neck and chest share the turn as in the game's own looks): ME1's and
  ME2's `BioPawn.SetLookAtTarget`, ME3's `SFXModule_LookAt.ChangeTarget`, at `idleGazeRank` (10: below the conversation world's
  100 and the game's authored 99999); a point round the room is a `SFXGame.BioLookAtTarget` made once per squadmate (as the
  conversation world's eyes stand-in) and moved there. **The game's looks win**: a chain holding a target we did not give (or
  ours at a higher rank) is left alone until it lets go (`squad gaze: <who>: the game's own look holds it`). Standing down (a
  conversation, a fight, off) takes back every look we gave.
- `[Squad] idleGaze = 1` turns it on; **off by default until the owner's yes** (a new player-facing default). `mevr gaze
  [status | on | off | auto]` for the session (status: each squadmate's glance and what its chain holds). Logs `squad gaze:`;
  snapshot `"mod"."squadGaze"`. **In the game (ME2, 2026-12-05, Freedom's Progress, Save 4 and the `freedom-veetor` fixture,
  the fake headset): not working yet.** The scheduler runs (60-70 picks a minute for two) and `SetLookAtTarget` takes our target
  for a moment, but the henchmen's chain is missing (no `m_oLookAtData`) or holds no target at rank 99999 between ticks, so the
  look is dropped at once (700-1000 sets a minute). The squad stayed armed the whole time, Jacob's pistol up 90 s after
  `mevr weapon away` holstered Shepard's gun (ME2's action state reads 1, combat, right after TryHolster; whether it turns
  explore in first person is the open question). The likely cause: armed henchmen have their heads held forward by the game. The
  look-at calls are a copy of `game/SequelLook.inc`'s (owned by the dialogue session): one
  shared look adapter for both is the follow-up.
