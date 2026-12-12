<!-- SPDX-License-Identifier: MIT -->
# Hands and body (VRIK)

Arm IK, calibration, the body under the player and at the player's size, hands, fingers, and what the view and culling do around the body. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Arm IK across root-motion steps

**Arm IK across root-motion steps** (every game; `core/ik/GoalStep`, `engine/BonePose` `GoalFrame`, research/le2-vrik.md):
the vault's pose moves the `Camera` bone up to 113 units in the mesh's space before the actor steps, and goals left in
that space rode the step (hands 0.7-1.0 m off for a frame); the writer solves in the goals' frame whenever the bone moved
past 1 unit since the goals were computed and the view hangs on it (not a held view). `mevr armik step [off|camera] [units]`.

## The goals in the frame the mesh is drawn in

**The goals in the frame the mesh is drawn in** (every game, research/84, gotchas/goals-drawn-in-the-next-frames-mesh): the
pose update writes them before the game turns the actor, whose turn the view doesn't share, so each tick of the pawn's turn drew
the hands 0.68 cm a degree off (the owner's "stutter" while walking); `ik::GoalsInNextFrame` repeats the last tick (the mesh's
turn, the view's place and turn, `ik::NextTickShare`, `ik::NextYawTurn` from the `DesiredRotation`). `mevr armik next on|off`;
`mevr armik trace <s> [label]` (game/HandsTrace: each drawn wrist against its goal and controller, per tick) with
`tools/le2-halcyon-run/hands.ps1` (replayed walks with the hands swept, `make-walk-recording.py --sweep`) and `tools/hands-audit.py`.

## The forearm turns with the hand

**The forearm turns with the hand** (every game, research/14 "The forearm's twist", gotchas/rigid-forearm-candy-wrapper; the
owner's candy-wrapper wrist palms up, 2026-11-26): `ik::PoseArm` carries the forearm's subtree rigidly but turns
`<Side>ElbowTwist1/2` about the forearm by 0.45 and 0.9 of the roll the controller's hand adds (`core/ik/ForearmTwist`, the roll
by swing-twist of the hand's change on its forearm, continuous to 209 degrees); `[Hands] forearmTwist`, `mevr armik twist on|off|auto`, the hands
trace's `Twist*` columns, `tools/wrist-audit.py`, `tools/le2-halcyon-run/wrist.ps1`.

## Guided calibration

- LE1 guided calibration ([research/25](../../research/25-calibration.md), HostServices v15): our menu's Body &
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

## The body under the player

- LE1 body under the player ([research/29](../../research/29-body-follow.md), `core/ik/BodyFollow`, `game/BodyFollow`):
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
  **No authored Shepard: the base pose and the pose covers** ([research/76](../../research/76-no-authored-shepard.md), T55):
  `game/BodyBase` poses the body from a still base under the solvers (`[Body] basePose = 1`, `mevr body base ...`); a mesh with no
  base of its own (ME2's and ME3's armour is built at run time; a fight never puts the gun away, so the holstered idle the base is
  learned from may never come) borrows a saved base of the same game whose bones fit, its rotations over the mesh's own offsets,
  until its own is learned; the last mesh built at run time is kept as `<GAME>-built-at-run-time.pose` (`body-base\`, beside the
  settings file; `mevr body base borrow on|off`, log `body base: ... borrowing`). A scene with no base saved or borrowable (a fresh
  install: ME2's Lazarus and ME3's Earth scenes come before the first holstered stand) plays the game's idle on the chest; the
  proposal (`[Body] baseProvisional = 1`, off by default until the owner's yes; `mevr body base provisional on|off` for a session)
  freezes the scene's own pose once it holds still (or after 3 s) as a **provisional** base, never saved, replaced once one is
  learned (status `"provisional": true`; research/119 section 5.1). `game/PoseCovers` composes parts of the player's
  tree without the game's motion while the tree ticks on (`mevr pose covers [lookat|steps|cast] [on|off|auto]`, heartbeat `pose
  covers:`): his own look-at chain, the sequels' start and stop steps, and **the power cast** (section 14, B5: ME1's and ME2's
  `BioAnimNodeBlendByPower` Casting, Release and Using onto Idle; ME3's `Custom_*` slots onto Source while a power's custom action
  runs, never the Biotic Charge). ME2's cast had moved the Camera bone the combat camera hangs on 1.4 m back. Measure a cast with
  `tools/power-vfx-audit.ps1 ... -TraceS 110 -Tree` and `python tools/skeleton-audit.py --still --arms --cast <trace>` (the spine,
  the arms, the Camera bone against God, `Prop01` against the right wrist).

## Hand contact with other characters

- **Hand contact with other characters** (every game, research/73, the owner's design 2026-11-18; `game/HandContact`, core
  `core/ik/HandContact`, unit-tested; `[HandContact]` in `ASI\<GAME>MEVR.ini`: `on` 1, `handRadiusM` 0.045, `rangeM` 2.5,
  `maxPeople` 8, `haptic` 1): each tick arm IK drives the hands first person, every other visible BioPawn within rangeM of
  Shepard becomes capsules from its own bones by name (`PartsFor`: spine, neck, skull, collars, arms, the hand past the wrist,
  thighs, shins; fingers, face, props, helpers, twist bones never), in arm IK's request (`Request::contact`, component space,
  unscaled with the goals); the writer (`engine/BonePose` `ApplyContact`, after the gun kick, before `PoseArm`) pushes each
  hand's palm sphere out of them, keeping the side it came from, a support-held left hand moving with the right. The
  controller is untouched (holsters, gestures). A click on contact and a hum while pressed. Nobody is pushed. Log `hand
  contact:`; snapshot `"mod"."handContact"`; `mevr contact [on|off|auto|people]` on all three games. Run on ME2's fake headset
  2026-11-30 (below).
  **The gun in the hand too** (research/73 section 5, 2026-11-24, the owner's "Alyx-like" collision; `[HandContact] gun`,
  `walls`, `otherHand` 1, `gunRadiusM` 0.025): the gun is a capsule along its bore (`ik::hand_contact::GunOnHand`, from
  `weapon::Grip`) moved with the palm as one rigid thing out of people and walls (`PushOutHeld`); walls are two
  `Engine.Actor.Trace`s a tick (`FillGun`: the right upper arm to the wrist, then the wrist along the gun past the muzzle;
  pawns and the player's own things passed over), each a `Wall` that holds off only what its trace showed beyond it (the
  arm's: the palm and the whole gun; the gun's: the gun from the hit on); the free left hand stops at the gun (not while the
  support grip holds or blends it; eased back in over 0.25 s). The shots follow the drawn gun (game/weapon takes only the
  kick out), so a gun stopped at a wall shoots from where it is drawn. `mevr contact gun|walls|otherhand on|off|auto`. Seen on ME1's fake
  headset 2026-11-24 (a pistol held off a locked door, research/73 section 5.3); people and the free hand not yet.
  **A person's own model, not a tube per bone** (research/104, the owner 2026-11-30: a hand goes through a woman's bust, a
  krogan's chest; `[HandContact] shapes` 1, `mevr contact shapes on|off|auto`): MEVR Setup fits capsules just under each
  character mesh's skin from the player's game files (`tools/rig` `mevr-rig contact fit-all`, `install/Bodies` `BuildContact`;
  the file `%LOCALAPPDATA%\MEVR\rig\<GAME>\contact-shapes.bin`, 3 to 13 MB, never committed). The game reads it
  (`core/ik/ContactShapes`: parse, find by mesh name and bone count, bind the carrier bones, place the capsules of the bones within
  1.2 m of the player, `Part::Body`) for each person's body and head; a model it lacks keeps the bone capsules (tier C), and
  tier B, the game's own physics bodies, is not wired yet. `mevr contact people` names each person's tier, the world bounds of
  their placed capsules next to their pawn (the check of the transform chain) and each hand's palm in the world. Offline (the
  bench, `mevr-contact-bench`): the sink in the model at the 95th percentile is 1.8 to 2.2 cm on a human, asari, krogan and turian
  against 5.8 to 20.5 cm for bone capsules. **Run on ME2's fake headset 2026-11-30**: the file read in 15 ms, Miranda's rigged
  MEVR body and Jacob on tier A (241 and 224 capsules in reach, centred on their pawns), a palm touching 1.2 cm in; ME1 and ME3
  not run in the game yet. **The world too, for both hands** (research/104 section 14): each hand's reach line from its shoulder
  through the wrist and a palm's length beyond is traced (`FillWorld`, like the gun's arm line) and a surface met holds the drawn
  palm off it (`PushOutOfWalls`, `Request::contact.freeWalls`), the gun hand with no gun included; `mevr contact walls on|off|auto`.
  Seen on ME2's fake headset against a door.

## The gun in either hand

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

## The body at the player's size (floor lock, body scale)

- LE1 body at the player's size ([research/58](../../research/58-body-scale.md), floor lock 2026-11-07; `core/ik/BodyScale`,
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
- **In held world views too** (the owner, 2026-11-30, after the council hearing: "my height matches whatever my actual height is
  ... if I was just controlling my regular body"; [research/69 item 50](../../research/69-conversations-everywhere.md)): a
  conversation or a moment shown in the world, first person, gets the same height every frame. The mod's adapters (ME1's
  `game/ConversationWorld` `StepHeldHeight`, the sequels' `game/SequelConversationWorld` `StepHeldHeight`) say with each tick what
  the held view stands on (`vr::floor_lock::HeldStand`, `StandFor`; `player::SetHeldView`, sent in the pawn sample's
  `heldStand`/`heldLock`, the size unchanged): at Shepard (the floor under his cylinder, read at the camera update), apart from
  him while the view walks alone (the floor under the player's own place), or nothing while Shepard is seated (the seat sets the
  eye). The host's `Correct` (`HeldApplies`, which wins over the on-foot gates) then puts the centre at that floor plus the live
  STAGE eye (the seated player's eye and the manual height as on foot), and the mod sets the held place's own height to where
  that puts it (`HeldBaseZ`), so a stand-down starts level. `floorLocked` stays the on-foot lock's (arm IK, body scale and the
  on-foot holds read it); the held lock shows in `centreZ`, `floorCorrection` and `pawnFloorZ`, and keeps the renderer's own
  look latch. Logs `floor lock: a held view stands at Shepard ...`, `floor lock: held ...: the eyes' height stepped ...` (any
  step over 3 cm in a frame), `floor lock: the held view ended after ... the eyes' largest error ...` (core `HeldWatch`);
  snapshot `"floorLock"."held"`, `"heldMaxErrorM"`, `"heldJumps"`. Broken run: `mevr convo eyeheight old` (the old easing of item
  44, no held lock).

## Camera shakes, camera collision, body bounds

**The game's camera shakes are off in VR** (`game/CameraShake`, research/71, 2026-11-12, [verify] in the game): the guns'
and the Mako's screen shakes (`SFXWeaponStatsBase.FiringShake`/`TightAimFiringShake`, `BioVehicleWheeled.JumpShake`/
`BoostShake`: `TheShake`'s amplitudes scaled at the source by `[Comfort] screenShake`, 0 by default, originals put back)
and the body's camera shakes (the AnimTree's `CameraShake` nodes, types Run, Rifle...: `SFXCameraMode.bIsCameraShakeEnabled`
cleared on the first-person on-foot modes unless `[Comfort] viewShake = 1`); the menu's Comfort > Movement rows Camera
shake and Running sway. Log `camera shake:`; snapshot `"mod"."cameraShake"`; `mevr shake [screen <0..1> | view on|off]`.
**The body's shake is off the pose too** (2026-12-11, research/71 section 3.5): the `CameraShake1-3` nodes' additive moves
Root and the Camera bone, so each sniper shot moved the body, the gun and ME1's view 4-5 cm back for 0.1 s with the gun kick
off; while the view shake is off in first person, `game/PoseCovers` composes them with no additive (`mevr pose covers shake
off`: the broken run).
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

## Fingers

- LE1 fingers ([research/43](../../research/43-fingers.md), `core/ik/Fingers`, `game/Fingers`; `[Hands] fingers`, `fingerCurlDeg` 70): first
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
