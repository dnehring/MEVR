<!-- SPDX-License-Identifier: MIT -->
# 76. No authored Shepard in first person: the audit and the plan

The owner, 2026-11-20 night, on the scene actions lane (research/75): "it will be strange to ever have Shepard's animation ever
take place. This is a rule." Then: "my rule about playing Shepard animations while in first person is a general rule."

**The rule.** In first person, Shepard's authored animation never plays on the body the player sees and is. What his body does
is the player's own: the tracked head, the controllers, the body follower's stance, the player's own stick walk.

Lane AUD1, 2026-11-20, offline: an audit of the code, the research notes and the session records already on disk. No game was
run and no C++ was changed. Every statement about play cites a measurement already made, or is marked **[verify]**.

**In one paragraph:**

- I found **28 places** where an authored pose still reaches the first-person body:
  - **17 on foot**, which every player has by default (section 2 A);
  - **7 in scenes held in the world**, which only exist with `[Cinematics] conversations = world`: experimental and off by default on ME1, release scope on the sequels (section 2 B);
  - **4 more**: the two fallbacks where the mod hands the body back to the animation, the Mako's seat, and hit reactions and knockdowns (section 2 C).
- By game: ME1 22, ME2 25, ME3 25. Most places exist on every game; the per-game ones are named in section 2. ME2 may have one more (its cutscene stand-in, [verify]).
- **What the player sees most** is everything between the hands and the floor, because arm IK has owned the arms on every game since VRIK:
  - the legs and feet: the idle's foot slide, the sequels' start and stop steps, the authored legs in every scene;
  - the spine and collars: the run's bob, the combat stance, and the draw, fire, cast, grenade, melee and reload additives;
  - whole-body actions: ME2's vault and ME3's roll.
- **In the sequels' held moments the arms themselves are authored.** Lane FPC8 retargets them onto the driven head (`ik::scene_hands`, `BodyAwayState::torsoOnly`). This is the one place where the rule reverses a decision made the same day.
- One mechanism covers most of the list: **the player's base pose** (section 3). Arm IK and the body follower already pose the body from the animation's pose. They would instead pose it from a still standing pose, held per skeleton, while the animation tree keeps ticking for its notifies and root motion.
- Five places need the owner's design answer first (section 6).

## 1. How Shepard's first-person body is made today

Each pose update follows one order. The engine composes the AnimTree in `UpdateSkelPose`. `engine/ClipPose::AfterPose` plays our generated clips (tools/motion), then the hair stage runs. Then `engine/BonePose`'s writer, fed by `game/ArmIk` and `game/BodyFollow`, writes `SpaceBases`:

| Bone group | Written by the mod (first person) | Left to the animation |
|---|---|---|
| `Root` subtree (whole body) | turned by what the spine's 30 degrees can't take; slid under the view (`[Hands] bodyMoveMaxM` 0.75; no limit on LE1 while `BodyAway().on`); lifted or lowered to the head (`crouchBody`, `crouchBodyUp`) | the subtree's shape: everything below that isn't written |
| Spine, collars | rotated so that the head bone reaches the head's pivot (`core/ik/TorsoPose`: twist from the animated shoulders, lean at most 35 degrees, 80 while head-driven) | the chain's curvature and relative motion within it: the run's bob of 13-16 cm at the chest (research/72), the additives' bend [verify how much of an additive the solve keeps] |
| Neck, head | carried rigidly by the spine; the head group hidden (`fpHideHead`, `OwnerNoSee`; ME2/ME3 `FpHideMeshes`) | the neck's own rotation; the look-at chain (`HMM_PLR_lookAt_Def`: neck and chest up to 50 degrees toward a target, research/72) |
| Arms, hands | two-bone IK to the controllers' grips (or the gun's frame); the support grip; the gun kick | the twist bones' authored share; in the sequels' held moments the whole arm (section 2, B1) |
| Fingers | curls added to the animated finger pose (`core/ik/Fingers`); a curl of 0 writes nothing | the base finger pose: the gun grip's four fingers, the foregrip hand (`Mode::Held` writes nothing), the free hand's relaxed pose, every authored finger pose in a reload, cast or gesture |
| Legs | only in three cases: `Leg::planted` (`[Hands] steadyIdle`, **off by default**); the crouch's leg IK (`crouchBody`); ME1's `Leg::stand` while a scene's view is away (`#if defined(MEVR_GAME_LE1)`, `game/ArmIk.cpp` 1636) | every other case: locomotion, idles, the combat stance, crouch ankles, the scenes' legs |
| `Prop01`, `Prop02`, `LHIK`, `RHIK` | the gun's frame through `weapon::Current` (re-measured when the hand settles: `Weapon.cpp` 119-126) | their animated motion during reloads and draws |
| `Camera`, `God` | **never** (CLAUDE.md "Never write Shepard's Camera or God bone") | the game's camera hangs on them |

**Where the mod stops posing the body.** `game/ArmIk.cpp` `Drive()`/`Stop(...)`:

- "not on foot": a game mode other than 0, unless `OnFoot()` admits a wrist screen, a conversation in the world, or `BodyAway().headDrives`. The Mako goes to `DriveSeated`.
- "no hand targets": no tracked controllers inside a held view (`HandTargets.cpp` 46-49).
- "head only": the torso only; the arms stay the animation's.
- **The anchor** (`HandTargets.cpp` 18-21, 61-81; `ik::FirstPersonAnchor`): the view more than 75 units from his *animated* head (45 units to come back) hangs the hands off that head. The body follower then takes its third-person branch, "the hips turn" (`BodyFollow.cpp` 438-450). So any authored move that carries the head away hands the whole body back to the animation.

No `Stop` is tied to a game action: melee, reload, cast, grenade, vault, roll and knockdown all keep the writer on as long as the anchor holds.

**What the player can't see.**

- No shadow of the authored body: character shadows (`LightEnvironmentShadows`) and dynamic shadows are off on every game since 2026-11-18 (`engine::adapter::kVrCharacterShadowsOff`, `game/SystemSettings`).
- The head is hidden.
- I know of no mirror in the three games that shows the player's body [verify: screen-space or cube-map reflections].

## 2. The audit

Columns: what still animates, whether a first-person player sees it, how often, the evidence, the rule's replacement, the risk (what the game needs the animation for), and whether it needs the owner. "Base" is section 3's base pose. "Rule" means the replacement follows from the rule directly. "Q*n*" points to section 6.

### A. On foot: every player, all three games unless named

| # | Place | Game | What animates | Seen? | How often | Evidence | Replacement | Risk | Owner |
|---|---|---|---|---|---|---|---|---|---|
| A1 | Idle sway and fidgets (`AddIdleOffset`, `AddIdleLoop`) | all | `Root` 2-3 cm, 15.8 cm in a fidget; chest, neck and collars 2.8-3.7 cm. The slide pins `Root`, so **the feet slide** | yes, looking down | always while standing; a fidget in about 1 trace of 3 | research/72 (Presidium trace 2026-11-14) | base above the hips; feet planted (`steadyIdle`'s `Leg::planted`, or base legs plus `Leg::stand`) | none: the idle has no notifies the game needs | rule; `steadyIdle` already awaits a headset look |
| A2 | Start, stop and skid steps | ME2, ME3 | the legs (only their root motion is refused: `UpdateStartSteps` answers RMM_Ignore) | yes, looking down | every stick push and let-go | research/38 "ME3's exploring start and stop" (lane AU9): "The animations still play on the legs" | ME1's flags (`m_bEnableStartAnim`/`StopAnim`/`SkidAnim` cleared) where the sequels have them; otherwise the start and stop nodes' child weight written to the plain run around `UpdateSkelPose`, as `exploreStance` writes `CombatMode` | the nodes' notifies [verify]; ME1 runs without them | rule |
| A3 | The walk, run and strafe legs | all | the legs, the authored cycle | yes | always while moving | research/29 "The legs keep the run" | **the player's stick walk** (Q1): keep the game's cycle as the stick walk's legs, base above the hips | none | Q1 |
| A4 | The run's lean and bob | all | chest, neck and collars 13-16 cm; `Root` up 9 cm; the elbows ride on them | yes (shoulders and elbows) | always while running | research/72: "the run's lean not handled" | base above the hips while moving | none | rule |
| A5 | Backing up while exploring | all (the explore set has no backward run) | the legs run 120 degrees off the motion | yes | every backward walk | research/29 "Backing up on the sequels"; trilogy-plan open question 19 | that question's options; with Q1 = procedural legs, a backward gait | | already asked (question 19) |
| A6 | Turn in place (`StandingAimTurn`, ME2's `m_bTurnInPlaceRequested`) | all | the feet step under a still player | yes [trace] | each turn the pawn can't make with the spine | research/72 | base legs and `Leg::stand` while the player stands; the steps are the pawn's, not the player's | none | rule |
| A7 | The combat stance (`AddCombatIdleOffset`, `StandingGunAiming`) | all; LE1's graft is `exploreStance` | the whole body; the spine turned toward the *game's* aim, not the hand's | yes (shoulders) | always with a weapon drawn | research/72; `exploreStance` off by default (research/38 A) | base above the hips (it supersedes `exploreStance`'s upper body); `PoseGraft`'s learned combat pose for `Prop01`/`LHIK` only | the aim blend is visual only [verify] | rule |
| A8 | Draw and holster (`WeaponEquip`: `CB_Draw`, `CB_Holster`) | all | the spine and collars; the arms are IK'd; the gun sits in its holster socket until the `SwapDrawAnim` notify | yes, briefly: `drawRate` 6 and holster 15 (0.16 s) | each draw | research/38 D (notifies at 0.41, 0.67, 0.97 of 1.17 s) | base; keep the tree ticking at the rate so that the notifies fire | **the notifies end `IsSwitchingWeapons`**: never stop the node, only cover its pose | rule |
| A9 | Fire additives (`CB_FireStart`/`Loop`/`End`) | all | the spine | [trace] | each shot | research/72 | base; the kick stays ours (`game/GunKick`) | none known | rule |
| A9b | The shot's body camera shake (`CameraShake1-3`, `BioAnimNodeCameraShake`: `FX_SniperFire1-3`...) | ME1 measured | **every bone under God**, Root and the Camera bone alike: 3.8-5.4 cm back for 0.1 s on a sniper shot, 1 cm on an assault rifle; the body, the gun and ME1's view jolt | yes (the owner, 2026-12-11) | each shot | research/71 section 3.5 (`mevr camera trace`, `mevr animtree active`) | covered: `game/PoseCovers` `CoverOwner::Shake` while the view shake is off | none: the flat view's shake is the game's when VR is off | rule (built 2026-12-11) |
| A10 | Reload | ME2, ME3 | the upper body, the fingers, **`Prop01` (the gun in the hand)**, `Prop02`, `LHIK`/`RHIK` | hands in view: yes [verify how much] | each reload (ME2 1.5 s; ME3 0.7-2.97 s) | research/thermal-clips.md (lines 60-89, risks 177-183) | base; `Prop01` held at the gun's grip frame; the gesture reload (T26, `[Reload] enabled`) is the player's own | ME3's `FadeOutReloadAnim`, `IKOff`/`IKOn` notifies: keep the tree ticking | rule |
| A11 | Power casts (`Power`: `BC_Start`/`Loop`/`End`) | all | the spine and collars; the right arm's cast under IK | yes [verify] | each cast | research/55 sections 8-9 | base, and the cast cover since section 14 (ME2's moved the Camera bone 1.4 m, ME3's the gun 68 cm); the release notify (`BioPawn.ReleasePower`, 0.57-0.58 s) keeps firing from the ticking tree, or comes from the mod as it already does with the weapon away (`PowerWheel.cpp` 1132-1185) | **the release is the animation's notify** | rule |
| A12 | Medi-gel (`UseFirstAid`) | all | as a cast; it draws the weapon | [verify] | rare | `Holsters.cpp` 76, 1355 | as A11 | as A11 | rule |
| A13 | Grenade throw (`CB_Grenade1` in `CombatActionList`) | ME1 | the upper body, played after the player's physical throw has already thrown | [verify] | each grenade | research/20 (196-224; open item "how that looks") | base; the `CreateGrenade`/`ThrowGrenade` notifies still launch it | **the launch is the notifies** | rule |
| A14 | Melee | all; ME3's heavy melee is opt-in | the spine and lunge (ME1 `Pistol_Whip`/`Rifle_Butt`; ME2 the weapon's `MeleePowerName`; ME3 action 58 with `SFXCameraMode_Melee` and a sync partner) | yes [verify] | each strike | research/20 "The trilogy's one path"; research/le3-melee-audit.md | base; the player's stroke is the melee. ME3's heavy melee camera mode and sync partner are a whole-body act: Q3 | `OnImpact` and the like: keep ticking; the lunge's root motion moves the pawn [verify] | rule; ME3 heavy: Q3 |
| A15 | Crouch | all | the crouch posture's spine curl and ankles ("heels off"); the legs straightened by IK to 98% | yes, looking down | every crouch | research/29 "The body up to a standing head" | base plus leg IK from the player's head alone (the crouch is then the player's own height) | VR cover judges from his animated crouched head (research/23 7.8): keep reading the pose from before the base | rule |
| A16 | ME2's vault (`MantleCover`, action 10) | ME2 | spine, hips and legs pitch, roll and bob; root-motion steps of 1.1-1.5 m; **the anchor goes third person for 0.7 s** (75-104 units) | yes | each vault | research/le2-traversal.md (the anchor row, "Nothing to take out") | Q3 | **`BodyStanceAnimEndNotification` ends it; the root motion carries the pawn over** | Q3 |
| A17 | ME3's roll and evade (A: `TryRoll`, actions 54-57), ladders, climbs | ME3 | the whole body, with root motion | yes [verify] | the pad's A sideways or back rolls today [verify] | research/le2-traversal.md (A and the stick, about line 332); research/le3-traversal-adapter.md | Q3 | root motion, the action's end | Q3 |

Also on foot, and not in the 17: the Mako's seat and the hit reactions are section C's C3 and C4. The camera shakes don't move the body (research/71; off in first person by default). The sprint is the run sped up (`StormOn` withdrawn), so A3 and A4 cover it. Cover snapping is refused on every game; a script's cover is left to the game and is rare.

### B. Scenes held in the world (only with `conversations = world`)

| # | Place | Game | What animates | Seen? | How often | Evidence | Replacement | Risk | Owner |
|---|---|---|---|---|---|---|---|---|---|
| B1 | **The scene's arms in a held moment** (`BodyAwayState::torsoOnly`; FPC8's `ik::scene_hands` retargets the matinee's hands onto the driven head; FPC7's carry before it) | ME2, ME3 | both arms, the hands and the props they hold | **yes: the hands in view, the glass rising to the face** | every held moment with the view with him: ME2 has 214 matinees that move him, ME3 100 (lane FPC2) | research/le2-conversations-in-world.md 14 (snapshots `2026-11-20_18-21-18-133`, `18-28-21-776`); sessions `20261120-181523-465-LE3-fpc8` (`convo-blend4-182808`: 0 findings), `-182957-755-LE2-fpc8-le2` | the controllers' arms in every held moment (`torsoOnly` false); a hand gesture the scene needs is a scene action (T54) | a prop his hand takes rides `Prop01` on the player's hand wherever it is (`lagM` 0.000: the prop follows the bone in the same frame) | **rule; it reverses FPC8's decision of the same day**: confirm (section 6, assumption 1) |
| B2 | Scene actions: Cancelled and the timeout (`offerS` 20 s) resume the held matinee and "**the authored animation plays (lanes FPC7 and FPC8's)**" | ME2, ME3 | the drink's arms (B1's) | yes | each B or timeout | research/75 section 3 (Cancelled) | Q5; lane ACT2 owns `src/game/SceneAction*` | the matinee's outputs (the drink count, the black screen) must still run | Q5 |
| B3 | The spine and pelvis past the drive's limits (`cw::StepHeadDrive`: bend 80, tilt 30, the slide's on-foot 0.75 m) | all | the lean the solve can't take back: ME2's Kasumi bar leaves the head 0.44-0.48 m off; the fallback hides the body past 0.6 m | yes (the body under the view, or gone) | every held moment that leans him | research/le2-conversations-in-world.md 13.2, 14.5 item 3 | base: nothing to drive back, so the body stands as the player stands and the hide becomes rare | none | rule |
| B4 | **The legs in scenes** | ME1: when the view is with him in a moment (no `Leg::stand`: `away.on` is false once it joins), while stick-walking in a conversation (the line's pose in place), with `worldLegs = walk`. ME2, ME3: **always**, because the leg stand block is LE1-only although the sequels' `BodyAway()` computes `legsStand` | the legs and feet: the matinee's walk while the track carries him and the player stands still; the drink's leaning legs | yes, looking down (ME1's chest armour hides most of the legs [verify]) | every held scene | `game/ArmIk.cpp` 1636 (`#if defined(MEVR_GAME_LE1)`); `game/BodyFollow.cpp` 410, 466, 508; `game/SequelConversationWorld.cpp` 2891-2913; research/69 "The legs under the player" | `Leg::stand` whenever a scene holds the view with him or away, on every game; while the player stick-walks, Q1's walk legs | none (bones only) | rule |
| B5 | Seats (`StepSeat`, `cw::PlayerSeated`, `IsSeatedScene`) | all (ME1 has one scene, `sta60_stripperseat`; on the sequels the rule exists but no seated scene has been reached; Purgatory's booth is `SeqAct_Interp_3`) | the legs, the pelvis and the sit-down; **the view follows his authored head into the seat** | yes: the view itself moves | rare | research/69 item 43; research/le2-conversations-in-world.md 11.3 | Q2 | the seat's place is the game's, and its animation only puts the body there | Q2 |
| B6 | The line's torso, neck and finger poses in a conversation | all | the arms are IK'd, but the chest and neck gestures survive under the solve's twist and lean, and the authored finger poses under the curls | hands in view, [verify how much] | every line in the world: ME1 309 non-bark conversations; the census counts 5,910 / 12,363 / 18,700 "not-hands" lines plus 198 / 631 / 1,641 "other-hands" lines (ME1 / ME2 / ME3) | research/74 section 4; `game/Fingers.cpp` 224-245 | base above the hips; the base hand plus curls | none | rule |
| B7 | Whatever else is done to him in a held scene ("other-actor": kisses, hugs, shoves, a hand on the shoulder, fights, being grabbed) | all | the whole body, synchronised to another actor | yes | the census's 57 / 183 / 483 such scenes (ME1 / ME2 / ME3), most of them lines | research/74 section 4 ("stays authored" was its proposal before the rule) | Q4 | two actors are synchronised: the other actor's animation expects his body | Q4 |

Not a violation, but next to it: in the sequels' moments with the view away, his pawn is hidden past 0.6 m, so the player has no body there at all. ME1 slides the body to the player (`BodyAway().on`, an unlimited slide) and the sequels don't (`bodyAway = false` off LE1, `ArmIk.cpp` 1198-1205). Porting B4 brings this over too.

**ME2's ANIMCUTSCENEs** park his pawn at the world's origin and play his part with the matinee's own `PC_`/`HMF_PC_` stand-in actor (research/le2-conversations-in-world.md 6.2). If that stand-in is drawn where the player can see it, the player sees an authored Shepard in the room. The FPC2 snapshots showed nobody at the player's place, and the question was left [verify with a stance record]. If it is drawn: hide it while the view is the player's. That follows from the rule, but the hide must be undone at the cutscene's end.

### C. Fallbacks: the body handed back to the animation

| # | Place | Game | What animates | Seen? | How often | Evidence | Replacement | Owner |
|---|---|---|---|---|---|---|---|---|
| C1 | The anchor in third person: a vault, 0.4 s after each cut in a moment (the head drive's `dip`), the provisional phase (up to 6 s after the cinematic switch) | all | the whole body, at the animation's place | yes, whenever it lands in view | each vault; each cut in a moment | research/le2-traversal.md (0.7 s per vault); `cw::StepProvisional` | while the view is the player's first person (on foot, or a scene that holds it), the body is posed from the base under the view whatever the anchor says. The anchor only decides first or third person when the *camera* leaves the player (a cutscene camera, the 3D screen) | rule |
| C2 | No tracked controllers ("no hand targets", "head only") | all | ME1 in a held view: the whole body. Elsewhere: the arms | rarely (a controller asleep or lost) | rare | research/69 item 35 (`15-00-31-canary-no-hands`) | base with the arms at the sides (Q6) | Q6 (minor) |
| C3 | The Mako's seat (`arm_ik::DriveSeated`) | ME1 | the torso ("The torso keeps the animation's", `ArmIk.cpp` 886); the legs and hands are ours | looking down in the cockpit | every drive | research/47 "Shepard in the seat" | the torso from the head, as on foot (TorsoPose with the seat's pelvis fixed); a seated base | rule |
| C4 | Hit reactions, knockdowns, ragdoll, death | all | `AddDamage0/1` (the upper body); a knockdown or getup (`Actions`: Fall, GetUp); ragdoll physics after our write; death goes to a game mode that isn't on foot | [verify]: never measured (god mode) | in combat | research/72; research/14 (physics overrides the write) | the additives: base (rule). A knockdown or ragdoll: Q4. Death is out (not on foot) | Q4 |

### Counts per game

| | On foot (A) | Scenes (B) | Other (C) | Total |
|---|---|---|---|---|
| ME1 | 13 (all but A2, A10, A16, A17) | 5 (B3-B7) | 4 | 22 |
| ME2 | 15 (all but A13, A17) | 7 | 3 (no Mako; the Hammerhead isn't built) | 25 (26 with the stand-in [verify]) |
| ME3 | 15 (all but A13, A16) | 7 | 3 | 25 |

## 3. The mechanism: the player's base pose

Arm IK and the body follower take the animation's pose as their starting point. Arms, spine and legs move from where the animation left them, and the rest of the pose stays the animation's. That is why nearly every row above is "the part nobody writes".

The fix is to start from **a still pose that belongs to the player's body**, never a playing animation, and to let the existing solvers pose it. The AnimTree keeps ticking underneath, so every notify fires and every root motion moves the pawn, which is what the game's logic needs. The body the player sees is no longer the tree's output.

### 3.1 What the base pose is

- **One still pose per skeleton and mesh:** each bone's transform in its parent's frame (`ik::CaptureRelative`, `core/ik/PoseGraft`).
- **Where it comes from**, in order:
  1. a frame of our own generated clip (tools/motion's ARDY flow: a neutral stand, retargeted to the skeleton; `engine/ClipPose` already poses a body from a `mevr-clip`);
  2. failing that, a frame learned once from the game's explore idle, standing still, holstered and not crouched, settled by `StillPose` as `PoseGraft` settles the combat pose. It is saved per mesh like `[Body.Shepard]` (`[Body.Base] <package.mesh>`), and the first load seeds it.
- **A frozen frame is not an animation playing.** Whether a learned frame of the game's own idle is acceptable is assumption 2 in section 6.
- **With a weapon drawn:** `Prop01`, `Prop02`, `LHIK` and `RHIK` from `PoseGraft`'s learned combat pose for that weapon type (the gun's place in the hand). The hand's four gripping fingers come from the same learned pose, frozen (A10, B6).

### 3.2 Where it is applied (`engine/BonePose`)

A new writer stage, `BasePose`. It runs after the goal-frame step (`GoalFrame`) and before the torso solve, only when arm IK drives first person:

1. **Read the animated pose first and keep it.**
   - **Every reader of "his animated" bones must get the pose from before the base**, so the writer stores it:
     - `FirstPersonAnchor` (the animated head);
     - `bone_pose::AnimatedHands` and `ik::scene_hands`;
     - `MarkHeadOf`, `arm_ik::AnimatedHeadComponent`;
     - VR cover's `JudgingEyes` (the crouched head);
     - the seat rule's head height (`cw::PlayerSeated`, `StepSeat`);
     - body scale's standing reference (`StandingReference::Measured`);
     - the hidden-head rules;
     - the records' `bodyFromEyesM`.
   - The writer already reads the animated head and hands before the torso (FPC8). Extend that to a published `AnimatedPose` with the bones those readers ask for. [verify each reader's read time: a reader in the mod's tick reads `SpaceBases` as the last write left them.]
2. **Replace the local transforms of the masked bones** with the base:
   - the spine, collars, neck and head;
   - the arms and hands;
   - the fingers (the open base hand, or the learned grip);
   - the legs, weighted by `1 - walkWeight`. `walkWeight` comes from the pawn's speed under the player's stick (ME1's 15/60 u/s rule, `TrackViewSpeed`), so a walking player's legs are Q1's.
   - **Never** `Camera`, `God` or anything under them. `Root` keeps its animated place, because the slide sets it anyway.
3. **Then the existing solvers, unchanged:**
   - the torso (turn, slide, lean, crouch lift);
   - `Leg::stand` (feet under the hips) or `Leg::planted`;
   - the arms (IK to the controllers);
   - fingers as curls on the base hand;
   - hand contact, the gun kick.
   - With a still base, the solvers' output no longer carries the animation's motion.

### 3.3 The core, settings and checks

- **The core** goes in `core/ik/BasePose.{hpp,cpp}` (MIT, pure):
  - `Masks` (bone groups by name, `ik::BoneNames`);
  - `Apply(pose, parents, base, mask, weights)` with parents first;
  - `Learn` (wrapping `CaptureRelative` and `StillPose`).
  - Tests in `tests/BasePoseTests.cpp` on LE1's Shepard skeleton (`tests/EyesInBodyTests.cpp`'s fixture): a run pose's chest bob, put through `Apply` and the torso solve, moves the chest under 0.5 cm relative to the head pivot; `Camera`, `God` and `Root` stay bit-identical; with the legs masked out the legs keep the input.
- **The setting:** `[Body] basePose` (1 by default since 2026-11-21, section 9.6: the owner's rule, measured on all three games). Also `mevr body base [on|off|status]`. Off is the broken run that every check compares against.
- **The log:** `body base: Shepard's body posed from its base pose (<source>: clip <name> | learned <mesh>)` once per mesh; a heartbeat with `walkWeight`.
- **The snapshot:** `"mod"."bodyBase"`.
- **Cost:** one local compose of about 100 bones per pose update, the same order of work as the arm chains' write already done.

### 3.4 Measuring it: an "authored motion" rule

The measure needs no headset.

- **Replay a still player:** `tools/make-walk-recording.py --plan stand:30 --hands chest`. Head and hands are still, so any motion of a drawn bone in the view's frame is authored by definition.
- **Trace it** with `mevr camera trace 20 base` (its 14 bones a tick).
- **Measure it** with `python tools/skeleton-audit.py`, extended with `--still`: each bone's largest move in the head pivot's frame over the stretch.
- **The thresholds:** under 0.5 cm for the chest, collars and neck, and under 1 cm for the knees and feet, standing; the same above the hips while walking with the stick.
- **The same rule live in scenes:** `authored-motion` in `tools/scene_audit.py`, fed by the records' drawn bones relative to the drawn eyes while the player's head and hands are still (records' `player.hands`).
- **ABSOLUTE once phase 2 lands.** The broken run `mevr body base off` must fail it.

## 4. The ordered plan

Each item is for all three games at once (rule 3, one code path). Each lists the files, the switch, and the check that closes it. ME1's compiled code must stay unchanged wherever an item says "sequels only" (rule 25).

### Phase 1: follows from the rule, cheap, no new mechanism

1. **The sequels' held moments: the arms the controllers'** (B1). **Done (lane NAS1, section 8.1).**
   - `game/SequelConversationWorld.cpp` passes `torsoOnly = false` in `StepHeadDriveTick("moment", ...)` (line 2453; today `!scene_action::OwnsArms()`).
   - Keep FPC8's retarget for the broken run only: `mevr convo headdrive arms scene` sets it again for one session. Never a setting (the owner's rule on removed methods).
   - Check: Purgatory's drink (`conversation-world.ps1 -Start fire:Engine.SequenceOp:Drinking.SeqAct_Teleport_0 -StartInput 0 -Hands chest -Stances` with `mevr action off`): `hands-off-controllers` 0; the records' `player.armsScene` false; the glass in the player's hand while it is equipped (`props[].hand`).
   - ME1: untouched (it never sets `torsoOnly`).
2. **The legs stand in every held scene** (B4). **Done (section 8.2).**
   - Drop `#if defined(MEVR_GAME_LE1)` around the leg stand block (`ArmIk.cpp` 1636-1658) and BodyFollow's away pieces (410-420, 466-470, 508-510). The sequels' `BodyAway()` already computes `legsStand`.
   - On every game, also stand the legs when the view is with him (`away.headDrives`), not only when it is away. ME1's joined moments then lose the matinee's walk under a still player.
   - `legsStand` comes from the player's stick (the sequels' rule) or the view's speed (ME1's `TrackViewSpeed`): one rule in the core, `cw::LegsStand(stickMag, viewSpeed, seated)`.
   - Check: Purgatory's drink and Kasumi's bar. The feet stay under the hips in the records: a new `player.feetFromHipsM`, flat, under 0.15 m. The broken run `mevr convo legs off`.
   - ME1's regression set `tools/conversation-audit.ps1` (same-pose before and after, rule 25: ME1's moments change by design, so the set's baseline is rewritten with the owner's knowledge).
3. **The player's look-at chain off in first person** (section 1's neck row). **Done (section 8.3).**
   - The player's own `SkelControlLookAt` controllers (`HMM_PLR_lookAt_Def`'s) get strength 0 while arm IK drives first person. Journalled, put back. Find them by class on the player's mesh.
   - The game's looks at other people are untouched.
   - Check: the 14-bone trace near people (research/72's [trace near people]); the chest's yaw relative to `Root` under 2 degrees.
4. **The sequels' start and stop steps** (A2) **(done, section 8.4)**: the start and stop nodes' weight written to the plain locomotion child around `UpdateSkelPose` (`game/CombatStance`'s `UpdateStartSteps` neighbourhood), or the sequels' own flags if `BioPawnBehavior` has them [verify with `mevr props`]. Check: `movement: response:` shows no start or stop step ticks; a leg trace at a push.
5. **ME2's cutscene stand-in** (section 2 B, ME2's ANIMCUTSCENEs) **(looked at, section 8.5: not seen drawn, no hide built)**:
   - First a stance record at Tali's reintroduction (`ANIMCUTSCENE_ProFre_200_TaliReIntro`) to see whether the `PC_` actor is drawn and where.
   - If it is drawn, hide it (`Actor.SetHidden`, journalled, put back) while the view is the player's.
6. **Scene actions' Cancelled** (B2): lane ACT2's, after Q5.

### Phase 2: the base pose (section 3)

7. `core/ik/BasePose` and its tests. **Done (lane NAS2, section 9.1).**
8. `engine/BonePose`'s `BasePose` stage and the published `AnimatedPose`, with every reader in step 1 of section 3.2 switched to it. **Done (section 9.2).** Check: `mevr-tests`; the trilogy build; ME1's objects compared (this stage changes LE1 by design, behind `[Body] basePose`).
9. The base's source: **the learned frame done; the ARDY clip wired, not generated (section 9.3).**
   - an ARDY neutral stand per game (`tools/motion/ardy-clip.py generate` then `retarget`, the README's flow; a held frame);
   - the learned idle frame as the fallback, saved per mesh.
10. **Done differently (section 9.3): the grip learned per weapon by the base itself.** The weapon drawn: `PoseGraft`'s learned combat pose for `Prop01`/`LHIK`/`RHIK` and the grip fingers. Retire `exploreStance` once the base covers A7 (its upper body is the base's).
11. **C2 done (section 9.3); C1 not built (9.7).** The fallbacks: C1 (first person from the base whatever the anchor while the view is the player's) and C2 (the arms at the sides).
12. **Not built (9.7).** The Mako's torso (C3): `DriveSeated` with a seated base (an ARDY seated frame, or the driver idle's learned frame) and the torso solve.
13. The measure (section 3.4): `skeleton-audit.py --still`, the scene audit's `authored-motion`. **Done (sections 9.4-9.6).**
    - Runs on the fake headset: on foot idle, run, draw and holster, a cast, a shot, a reload (ME2, ME3), a crouch, a grenade (ME1); Purgatory's drink; Kasumi's bar; ME1's regression set.
    - Snapshots for the looks.
    - The headset line in notes/headset-checklist.md.

Phase 2 closes A1, A4, A6-A13 (A6's feet with `Leg::stand`), A14's light melee, A15, B3, B6, C1-C3, and the additive half of C4.

### Phase 3: after the owner's answers

14. **Held by the owner (2026-11-21, section 6.1); the switch is `[Body] baseMovingLegs` (section 9.1).** Q1, the walking legs: keep the game's cycle under the stick, or our own gait (an ARDY walk sampled by the pawn's speed through `engine/ClipPose`). **The procedural option is built** (`baseMovingLegs = steps`, off by default, the owner's comparison; lane STEP1, [research/79](79-stepping-legs.md)): planted feet that step as the body moves, ported from RenIK.
15. Q2, seats. **Built (lane SEAT1, section 11).**
16. Q3: ME2's vault, ME3's roll, ladders and heavy melee. **The roll and heavy melee: section 10; the vault through the base body: section 11.4; ME3's ladders wait for a fixture.**
17. Q4: what others do to him (scenes and knockdowns).
18. Q6, the no-controller arms. **Done (Q6 (a), section 9.3).**

### Out of scope (the player isn't in first person, or doesn't see the body)

- Conversations and cutscenes on the 3D cinema screen (the default on every game), the 13 set pieces, the presence rules' scenes: third person, and the player isn't Shepard there.
- The front end, the flat screens, the galaxy map.
- The squad screen's figure in the UI world (`game/UiWorldFigure`).
- Death and game over (not on foot).
- Halcyon's third person (K): a developer view.
- The hidden head's face and FaceFX.
- Camera shakes (not the body; research/71).

## 5. What the game depends on, in one list

The base pose changes what is drawn, never what the tree does. The game keeps every notify:

- `SwapDrawAnim`, `FadeOut`, `Finish`, `EquipFinished`;
- `ReleasePower`;
- `CreateGrenade`, `ThrowGrenade`;
- `OnImpact`;
- `FadeOutReloadAnim`, `IKOff`/`IKOn`;
- `BodyStanceAnimEndNotification`.

It keeps every root motion: the vault's steps, the roll, the melee lunge [verify], the start steps' (refused today on the sequels).

**What reads bones for gameplay:**

- the gun's muzzle: the gun mesh on the IK'd hand, already;
- the grenade's launch point: a hand socket, already the IK'd hand [verify];
- melee traces [verify: `BioPlayerMeleeScript`];
- the hit boxes of the player's physics asset, which follow the drawn bones: a hit's bone may change, its damage doesn't [verify];
- VR cover's crouched head, which reads the animated pose (section 3.2 step 1);
- Umbra and culling: the body's boxes are padded already (`engine/BodyBounds`).

**What stops a whole-body act cold.** Skipping the animation would need the game's end condition (the vault's end notify, a roll's action end) to come by another route. That is why Phase 3 never stops a node, only covers its pose or refuses the act before it starts.

## 6. Owner questions

**The owner's answers (2026-11-21, "All recommendations"):**

- **A.** FPC8's scene hands are superseded; a hand gesture a scene needs becomes a scene action (T54).
- **B.** A still pose held under the player's tracking counts as the player's body, not as an animation.
- **Q1 (a):** while the stick walks him, the game's locomotion cycle stays the legs, the base pose above the hips.
- **Q2 (a):** a seat is a place: one move down under a dip, a still seated lower body, the player's arms and head.
- **Q3 (a):** the base body through ME2's vault and ME3's ladders, legs tucked, the view level, root motion and the end notify
  still the game's; ME3's roll from A refused on foot in VR (as cover snapping is); heavy melee stays opt-in. Built: section 9.3.
- **Q4 (a):** held scenes where someone acts on him (the census's `other-actor` kind: hugs, kisses, fights, grabs) go to the 3D
  screen by a rule from the census kind; on foot a knockdown hides the body below the shoulders under a dip, with a haptic. Built:
  sections 9.1 and 9.2.
- **Q5 (a):** already the owner's "the scene at once" (lane ACT2 built it).
- **Q6 (a):** no tracked controllers: the base pose's arms at the sides.
- Scene actions: the glass stays on the bar's edge and the player steps up to it (nothing moves the player); a refused drink still
  counts (the matinee's own end).

**Assumptions the plan makes** (say if not; both answered yes above, A and B):

1. **FPC8's scene hands are superseded.** The owner decided "He needs to actually move his arms, pick up the drink" hours before the rule, and the rule reverses it: the arms are the controllers' in every held moment, and a hand gesture a scene needs is a scene action (T54).
2. **A frozen pose is not an animation.** A still standing frame (ours from ARDY, else learned once from the game's idle) under the IK is the player's body.

**The questions** (each with its options; the recommendation first):

- **Q1. The legs while the player walks with the stick.**
  - (a) The game's own locomotion cycle is the stick walk's legs (the rule names the stick walk as the player's own), with everything above the hips the base. Recommended: no new motion, and the cycle matches the pawn's speed and direction. Backing up stays open question 19.
  - (b) Our own gait: an ARDY walk and run sampled by the pawn's speed and direction (`engine/ClipPose`). The legs are then entirely ours, and backing up gets a real backward walk.
  - (c) Standing legs sliding with the pawn.
- **Q2. Seats** (the view follows his authored sit-down today).
  - (a) A seat is a place, not an animation. Under a short dip the view moves once to the seat's eye height, like a seated play position. The lower body takes a still seated pose from the seat (an ARDY seated frame placed by the seat's pelvis), and the arms and head are the player's. Standing up is the reverse. Recommended.
  - (b) The view stays the player's real head and the body stands beside the seat (no sitting).
  - (c) As today.
- **Q3. Whole-body traversal** (ME2's vault; ME3's roll, evade, ladders, climbs, heavy melee).
  - (a) The base body through the move, the legs tucked by IK toward the pawn's floor, the view level as now, the root motion and the end notify the game's. Recommended for the vault and ladders. **ME3's roll refused in VR on foot** like cover snapping: the player can't roll, and A stays use and vault. ME3's heavy melee stays opt-in with the base body.
  - (b) The body hidden below the shoulders during the move.
  - (c) Authored as today.
- **Q4. What others do to him** (research/74's "other-actor": a hug, a kiss, a hand on the shoulder, a fight; on foot, a knockdown or a ragdoll; ME3's grabs by Banshees and Brutes).
  - (a) Held scenes of that kind go to the 3D screen by rule, from the census kind (a presence-like rule, not a hand list). On foot, a knockdown or ragdoll hides the body below the shoulders and dips the view for its length, with a haptic; the additive hit reactions are the base's. Recommended.
  - (b) The body stays the player's and the other actor's animation plays against it (their hands land in the air).
  - (c) Authored (research/74's proposal before the rule).
- **Q5. A scene action's B or timeout** (lane ACT2).
  - (a) The matinee plays through fast to its put-down with the player's arms (the effect happens without the gesture: the glass shows in and leaves the hand). Recommended.
  - (b) The rest of the scene on the 3D screen.
  - (c) As today: the authored drink plays.
- **Q6. Without tracked controllers.**
  - (a) The base's arms at the sides. Recommended.
  - (b) The body hidden.

### 6.1 The owner's answers (2026-11-21, "All recommendations")

- **Assumption 1 (A):** FPC8's scene hands are superseded; a hand gesture a scene needs becomes a scene action (T54).
- **Assumption 2 (B):** a still pose held under the player's tracking counts as the player's body, not as an animation.
- **Q1 (a)**, then **held** the same day (the owner, through the coordinator: "I don't know what that's going to look like if I'm
  not using the same walking cadence"): while the pawn moves, the legs stay exactly as they are today; the base pose is built so
  that the legs below the hips can later come from another source (the game's cycle, a procedural step driven by the body's
  ground speed, or standing legs) behind one switch (`[Body] baseMovingLegs`, section 9.2).
- **Q2 (a):** a seat is a place: one move down under a dip, a still seated lower body, the player's arms and head.
- **Q3 (a):** the base body through ME2's vault and ME3's ladders, legs tucked, the view level, the root motion and the end
  notify still the game's; ME3's roll from A refused on foot in VR (as cover snapping is); heavy melee stays opt-in.
- **Q4 (a):** held scenes where someone acts on him (the census's `other-actor` kind) go to the 3D screen by a rule from the census
  kind; on foot a knockdown hides the body below the shoulders under a dip, with a haptic.
- **Q5 (a):** a scene action's B or timeout is the owner's "the scene at once" (lane ACT2 built it).
- **Q6 (a):** no tracked controllers: the base pose's arms at the sides.
- Scene actions: the glass stays on the bar's edge and the player steps up to it (nothing moves the player); a refused drink still
  counts (the matinee's own end).

### 6.2 The owner's answers to the lanes' follow-ups (2026-11-21, "All recommendations")

The questions lanes NAS2, NAS3, STEP1, STEP2 and SEAT1 left; every answer keeps what was built:
- **The base pose stays on by default** (`[Body] basePose = 1`) although ME1's regression set shows 1-2 units of `authored-motion`
  in Girard's and Zabaleta's conversations (section 9.8, the cause still open).
- **`exploreStance` is retired once the owner has seen the base pose in the headset** (the base covers its upper body; the
  headset checklist's base-pose line carries it).
- **Scenes in the acted-on table where only Shepard gets hurt stay on the 3D screen** (Kasumi's failed pours, ME3's shuttle jolts:
  the rule follows the census kind; section 10.1).
- **A conversation with one acted-on line goes to the screen whole** (no per-line switch).
- **Flinches (`StandardImpact`) and ME2's on-fire reaction are not knockdowns** (section 10.2). Since 2026-11-26 (the owner: "stop this behavior entirely") the flinches are refused for the player in VR first person on every game (lane HIT1, research/92; C4's additives on ME1 too). Since 2026-12-01 (the owner: "Refuse staggers") ME2's and ME3's staggers and stumbles are refused with them (research/92 section 5); knockbacks, blows, ragdolls and grabs keep section 10.2's dip and hide.
- **The walking legs' default stays the game's cycle** (`[Body] baseMovingLegs = animation`) until the owner's headset comparison
  with `steps` (research/79).
- **The stepping legs keep their body drop** (up to 0.15 m at a walk, no foot slide) **and their short, quick run steps** (up to 3.4
  a second on ME3, within the straight legs' reach; research/79 section 6.4).
- **A scene that seats Shepard with no chair under him seats him where he stands** (the sequels' withheld placement; no cut to the
  chair; section 11). **Amended 2026-12-01** (the owner, Jacob's meeting on Lazarus): only for a seat within 1.5 m of the scene's
  place for Shepard; farther, the seat's dip takes the player to that place (`worldSeatAtMark`,
  research/le2-conversations-in-world.md section 24).
- **The vault's 0.1 s bend at the landing is accepted** (the body follower meeting the drop; section 11.5).

## 7. [verify]

- How much of an additive (the run's bob, a draw's bend) survives today's torso solve, measured with the still-player trace (section 3.4) before phase 2. That number decides how much phase 2 is worth on foot.
- Each reader's read time of "the animated" bones (section 3.2 step 1).
- ME2's ANIMCUTSCENE stand-in drawn or not (Phase 1 item 5).
- The grenade's launch socket, melee traces and the hit boxes under a changed pose (section 5).
- ME3's roll from A in VR today (research/le2-traversal.md says [verify in the game]).
- Reflections that show the player's body.
- ME1's chest armour hiding the legs from the first-person eye (research/69 "The legs under the player").

## 8. Phase 1, built (lane NAS1, 2026-11-20 night)

Items 1-4 of section 4's Phase 1 are built for every game they apply to; item 5 was looked at; section 0 of research/75's ME2
conflict (Kasumi's first frame) is item 6 below. Runs on the fake headset: ME3 stretch `%LOCALAPPDATA%\MEVR\sessions\
20261120-224903-040-LE3-nas1-le3`, ME2 stretch `...\20261120-225657-566-LE2-nas1-le2` (both restored, 0 differences), ME1's
regression set (8.7).

### 8.1 Item 1: the sequels' moments' arms are the controllers'

- `game/SequelConversationWorld.cpp`, the moment's `StepHeadDriveTick(..., gSceneArmsOn && !scene_action::OwnsArms(), ...)`:
  `gSceneArmsOn` is false by the rule. `mevr convo headdrive arms blend|carry [nearM farM [swingS]]` turns lane FPC8's scene
  hands (or FPC7's carry) back on for the session (the broken run); `mevr convo headdrive arms controllers` is the rule again.
  Never a setting. The records' `player.armsScene` is false and the log says `his arms on the controllers`.
- ME3, Purgatory's drink with `mevr action off` (`convo-drink2-225422`): `the player's head drives Shepard's body (the view with
  him; his arms on the controllers)`, both arms 0.0 units from their targets in every heartbeat, **0 findings**, his drawn head at
  most 0.18 m from the eyes; snapshot `2026-11-20_22-54-41-787-left.png`: first person over the bar, the hands at the chest, the
  glasses on the bar, nobody in front of the eyes.
- ME2, Kasumi's bar with the authored drink (`convo-kdrink-225844`, `convo-kaction-225937`): the same line, 0 findings; snapshot
  `2026-11-20_22-59-53-511-left.png`: both hands on the controllers, the matinee's glass (its prop on `Prop01`) in the right hand.

### 8.2 Item 2: the legs stand in every held scene, every game

- The core rule: `cw::LegsStandWanted(LegsStandFacts)` and `cw::StepLegsStand` (`core/vr/ConversationWorld`): only in a held
  scene (`viewAway`: BodyAwayState::on; `withHim`: the head drive), never seated or while the player walks; by the view's speed
  1 under 15 u/s, 0 over 60 (ME1's TrackViewSpeed numbers, which now call it); eased 4 per second. Tests in
  `tests/HeadDriveTests.cpp`.
- `game/ArmIk.cpp`: the leg stand block is no longer `#if defined(MEVR_GAME_LE1)`; it runs whenever `BodyAway().legsStand > 0`
  (log `arm IK: the legs stand under the player by leg IK in a held scene (weight W, the view with him | ...)`).
  `mevr convo legs on|off` (`arm_ik::SetSceneLegs`): off is the broken run.
- `game/BodyFollow.cpp`: the away pieces (the unlimited slide, the floor's rise, the legs' speed 0, no planting) run on every
  game: on the sequels the body stands under the view in every held scene, wherever the animation leans him. ME1's object is
  identical.
- The sequels' `BodyAway()`: `legsStand` from the core rule (seated covers a moment's seat too).
- **ME1** (commit `cb9a6ae8`, the bug against the rule): a moment whose view rejoined him (`headDrives`, `away.on` false) kept the
  matinee's legs; `BodyAway()` now gives `legsStand` there too (`withHim`, eased by `gLegsStand`).
- In the game: ME3 drink `the legs stand ... (weight 1.00, the view with him)` from the moment's first tick; `torso: ... the view
  0.90 m from where the game put Shepard, body slid 0.90 m; Shepard's head 0.05 m from the head's pivot` (the drink's lean taken
  back by the unlimited slide). ME2 Kasumi and Tali's conversation: the same line. The records' `player.feetFromHipsM` proposed in
  section 4 is **not built** (the legs' place is read from the log and the snapshots).

### 8.3 Item 3: the player's own look-at chain at strength 0

- `engine/bone_pose`'s **pose covers** (new): per owner (`CoverOwner::LookAt`, `Steps`) the mod publishes controls and blend nodes
  of the player's tree (`PublishCovers`); around `UpdateSkelPose` each control's `ControlStrength` is written 0 and each blend's
  chosen children's weight moved onto another, the compose runs, and every value we wrote is put back (a value the call changed
  stays the call's). Checked each call (mesh, tree, children buffers, game thread, 500 ms age); the tree's `NodeTickTag` moving
  during the call stops that owner for good (`TICKED INSIDE` in the heartbeat; never seen). SEH, journalled `BonePose.cover`.
- `game/PoseCovers` (new, every game): while `arm_ik::FirstPerson()`, every `Engine.SkelControlLookAt` on the player's tree is
  covered (re-found every 2 s). Found on ME2 and ME3: five `BioPawnLookAtController`s (`Eye_Right`, `Eye_Left`, `Head`, `Neck`,
  and `Chest`; ME1 the same five), all at strength 1.0 while the player stood in first person (`last 5.00` in the heartbeat). The game's own
  look logic and everyone else's looks are untouched. `mevr pose covers [lookat|steps] [on|off|auto]`; heartbeat `pose covers:`.
- **ME1** (commit `89ef282e`, the bug against the rule): the same owner on ME1 (before, LE1 was gated off in the first commit).
- Not measured: research/72's trace near people (the chest's yaw against `Root` under 2 degrees). The heartbeat proves the
  strengths were 1.0 and composed 0; the look of it is the headset's.

### 8.4 Item 4: the sequels' explore start, stop and skid steps

- ME2's tree (`mevr animtree` in `20261118-133454-007-LE2-au6-me2`): `BioAnimNodeLocomotion 'ExploreLocomotion'`, children
  `Idle Start Moving Stop SkidTurn PoseHolder`; ME3 has the same class (one node found). `game/PoseCovers` covers each such node
  with Start and SkidTurn's weight on Moving and Stop's on Idle whenever `combat_stance::StartStepsActive()` (UpdateStartSteps
  refuses their root motion: VR on foot, `[Hands] startStopAnims = 0`). The run's and the idle's children compose at their last
  ticked frame while the start or stop plays (a still frame, not the step).
- ME3, four pushes and let-gos replayed (`make-walk-recording.py --plan stand:2,forward:0.8,stand:1.5,back:0.8,...`): `steps on (1
  found) ... 513 covered`, 0 kept the call's, 0 rejected; `movement: response:` unchanged (`speed 0, 389, 388 ...`: the root
  motion lever still answers, the pawn starts at once). **Not seen by eye**: a leg trace or snapshot at a push is left.

### 8.5 Item 5: ME2's cutscene stand-in

- Tali's reintroduction (`convo-tali-230435`, moment 8; and moment 4 by hand): the records list one Shepard, his pawn hidden by
  the moment's rule at the world's origin; no other actor of the cutscene is a pawn the records see. In the snapshots of the moment
  (`2026-11-20_23-05-09-500` to `23-05-18-058`, with FPC2's `01-27-09` to `01-27-17`) nobody in Shepard's armour is drawn in the
  player's view. **No hide built.** Where the `PC_` actor stands (or whether it exists in LE2's cut) is still [verify] by a dump of
  the cutscene's actors while it plays (`mevr instances Engine.SkeletalMeshActor` during the first 13 s; two refires after a
  reload started nothing).
- The moment's records name `hands-off-controllers` (2.98 m) and `look-at-body` while the view stands apart from his hidden pawn:
  FPC7's apart case, not new.

### 8.6 Item 6: Kasumi's bar's first frame (ME2)

- Before: the matinee's first frame leaned him over the bar and the body stayed there (ACT2's `21-54-33-727-left.png`: his back
  1.2 m ahead), because the sequels' slide was capped at the on-foot 0.75 m.
- Now (8.2's unlimited slide): `arm IK: first write, torso ... body shift 98.7 units` 10 ms after the moment began, `the view 1.41 m
  from where the game put Shepard, body slid 1.41 m; Shepard's head 0.09 m from the head's pivot`; the records 0.10-0.15 m after the
  first; 0 findings. The summary's `at most 1.23 m` is the first tick only, read before arm IK's first write (the pose the engine
  composed that tick). Snapshot `2026-11-20_22-59-53-511-left.png`.

### 8.7 ME1

- Commits: `cb9a6ae8` (the legs in a rejoined moment), `89ef282e` (the look-at chain). The other commits change no LE1 behaviour.
- Objects (LE1 mod, against the lane's base build of 5254169f, non-debug sections): 208 identical; `ArmIk`, `BonePose`,
  `ConsoleRequest`, `Mod`, `ReflectCheck`, core and game `ConversationWorld` differ by this lane's code; `PoseCovers` new;
  `BodyFollow` and `CombatStance` identical.
- The regression set (`tools/conversation-audit.ps1 -IgnoreSlot`, once after the batch): 16 scenes (session `%LOCALAPPDATA%\MEVR\sessions\2026-11-20_23-06-02-audit`, ASI 0.4.0+89ef282e33: both ME1 commits in), 3 findings, 3 against the baseline: Liara's intro moment `Shepard's head from the eyes None -> 0.09 m` (a value measured where the baseline had none: his head with the eyes), Zabaleta `squad-behind` (Tali behind the player 33.6 s in, after the wander) and Girard `looks at his body 0 -> 1`. **Run again alone** (`-Only sta20_zabaleta_dlg,sta30_girard_dlg`): 0 findings, 0 regressions, so those two were run-to-run variance. Logs: `arm IK: the legs stand under the player by leg IK in a held scene (weight 1.00, the view with him)` and `pose covers: the player's look-at chain: 5 found` (`Eye_Right`, `Eye_Left`, `Head`, `Neck`, `Chest`), all covered at 1.0 each. The baseline was not rewritten (the owner's knowledge: section 4 item 2).

### 8.8 Left

- The legs' and the steps' look by eye (a snapshot looking down at a push; a leg trace) and `player.feetFromHipsM`.
- The look-at chain's measure near people (research/72's trace).
- ME2's stand-in actor itself (8.5).
- Moments this lane: ME3 1 held (the drink; the first fire after the ride started nothing), 0 to the 3D screen; ME2 5 held (Kasumi's
  walk to the bar and 2 drinks, Tali's reintroduction twice, once by hand), 0 to the 3D screen.

## 9. Phase 2, built (lane NAS2, 2026-11-21)

Items 7, 8 and 13's tools are built for every game, item 11's C2 (Q6) too; item 9's ARDY source is wired (`[Body] baseClip`)
with the learned frame as the source in use; item 10 is the learned grip per weapon. `[Body] basePose` is **on by default**
since section 9.6's verdict (it was off while it was measured). Each part below says how to run it again.

### 9.1 The core: `core/ik/BasePose` (MIT, `tests/BasePoseTests.cpp`)

- `Classify(Skeleton)` groups the bones by structure: `Root` (the body's root, game/ArmIk's `body`: LE1's `Root`), `Hips`
  (between it and the hips: `Pelvis`), `Legs` (each hip's subtree, `ik::FindLegChain`), `Arms` (each upper arm down to the
  hand), `Grip` (below the hand bones, and `Prop*`, `LHIK`, `RHIK` wherever they hang), `Upper` (everything else of the body:
  spine, collars, neck, head, face). `None`: the kept bones themselves (`God`, `Camera`) and everything outside `Root`'s subtree.
  ME2's Shepard (`HMM_ARM_CTHk_MDL` and the composite body): 110 bones: root 1, hips 1, legs 10, upper 42, arms 14, grip 33,
  untouched 9.
- `Apply(pose, parents, groups, base, weights, up)`: each grouped bone's transform in its parent's frame blended from the
  animated one toward the base's by its group's weight (`upper` for Upper and Arms; `legs` for Root's rotation, Hips and Legs;
  `grip`), composed onto its parent as posed, parents first; `Root` keeps its animated place; with `legs` above 0 the body's
  subtree moves along `up` so its lowest bone sits where the animated pose's lowest bone was (the feet on the animated floor: a
  crouch's lowered `Root` under the base's straight legs is lifted, and the torso's crouch lift then brings the body down to the
  player's head with the planted legs bent).
- `LegsWeight(groundSpeed, MovingLegs)`: 1 under 15 u/s, 0 over 60 (ME1's TrackViewSpeed numbers), eased 4 a second, with
  `MovingLegs::Animation`; always 1 with `MovingLegs::Base`. **The one switch for the legs while the stick walks him** (the owner
  held Q1 on 2026-11-21): `[Body] baseMovingLegs = animation` (the default: the legs exactly as before the base, the game's
  cycle) or `base` (the base's standing legs sliding with the pawn, Q1 (c)), or since lane STEP1 `steps` (procedural stepping
  legs: the base's legs with each foot planted and stepping by leg IK, research/79; an option to compare, off by default). An
  ARDY gait (Q1 (b)) would be one more `MovingLegs` value.
- Tests: the run's chest against the head through `Apply` and `PoseTorso` moves 0.00 units with the base and 2.28 without
  (`MEVR_BASE_POSE_REPORT=1` prints it); God, Camera and Root bit for bit; with the legs' weight 0 the legs are the input; the
  crouch's floor shift; the grip's weight 0 keeps `Prop01` in the hand as animated; Format/Parse round trip; the groups.

### 9.2 The writer stage and the readers (`engine/BonePose`)

- `Request::basePose` (`enabled`, `groups`, `base`, `weights`, `capture`), copied by `TakeRequest` (gotcha
  `bone-pose-request-field-not-copied`: the first run learned nothing until it was).
- Order in `Write`: the animated pose sampled (`AnimatedPose()` new, `AnimatedHead()`, `AnimatedHands()`, `UnscaledBody()`), the
  capture for learning (`LatestBaseCapture()`), the goals' step (GoalFrame), **the base**, then the torso, the scene's hands (they
  read the pre-base copy), the arms, the legs, the fingers and the body's scale as before. `LatestBase()` gives the last result.
- **The readers of "his animated" bones** (section 3.2 step 1) all go through those samples, taken before the base: the anchor
  (`hand_targets` from `AnimatedHead`), `arm_ik::AnimatedHeadComponent` and through it `MarkHeadOf` (ME1) and
  `ShepardSceneHead` (sequels), VR cover's `JudgingEyes` (game/VrCover), the seat rule (`PlayerSeated`, `StepSeat` from
  `MarkHeadOf`; the sequels' `cw::StepSeat` from the same head), body scale's standing reference (`UnscaledBody`), the scene's
  hands (the writer's pre-base copy). No reader was found that takes the player's drawn `SpaceBases` for an animated place (grep
  `SpaceBases(` and `BoneLocation(` under src/game: the others read drawn bones on purpose: the gun, the HUD's wrist, hand contact's
  other people, the records' drawn hands).
- The records' `player.hands` (arm_ik::HandsJson, ME1's and the sequels' records and the snapshot's `hands`) carry `chestInHead`
  (the drawn top of the spine in the drawn head bone's frame, units) and `gripsInHead` (both controllers' grips in the head's axes,
  metres), for the scene audit's rule.

### 9.3 The mod: `game/BodyBase` (every game)

- Learning: while arm IK drives first person on foot, standing still (under 5 u/s), holstered, not crouched, outside a held
  scene and the menus, the writer captures each call's animated pose (each bone in its parent's frame); `ik::StillPose` (10 calls
  within 0.3 units and 1.5 degrees on the spine, arm and leg chains; else again after 3 s) takes the frame. Saved to
  `%LOCALAPPDATA%\MEVR\body-base\<GAME>-<package.mesh>.pose` (one line per bone: name, translation, rotation, scale), read back
  at the next load; a mesh the game builds at run time (`Transient.` names) is learned each run. ME2 learned in 0.2 s of the first
  still stand. Log `body base: Shepard's body posed from its base pose (learned from the idle, 10 frames still: <mesh>)`.
- Item 9's ARDY source: `[Body] baseClip = <clip>` (a tools/motion clip folder name or a `.mevrclip.json`): its first frame's local
  rotations replace the mapped bones' over the learned frame (the game's bone lengths kept). **No clip was generated in this lane**
  (a neutral stand needs Shepard's skeleton per game first: `ardy-clip.py skeleton --game LE2 --package <his body's package>
  --mesh <his body mesh>`, then `generate --name stand-neutral --prompt "a man stands still, relaxed, arms at his sides"
  --duration 3`, `retarget --name stand-neutral --clip-name stand-neutral-me2 --skeleton <mesh> --loop none`): the learned frame is
  the source in use.
- Item 10, the weapon drawn: the Grip group (fingers, `Prop01`, `LHIK`, `RHIK`) learned per weapon key the same way while standing
  still with it drawn (`body base: the grip for weapon 0x... learned (33 bones held in the hand)`); until then the animation's grip
  (weight 0). The upper body with a weapon drawn is the base's, so `exploreStance`'s upper body is superseded while the base is on
  (`exploreStance` stays off by default; not removed).
- Item 11's C2 (Q6 (a)): no hand targets in first person with the base on: the torso under the view, the arms `Off`, the base's
  arms at the sides (status "no hand targets: the torso under the view, the base pose's arms at the sides"). **C1 is not built**
  (the anchor still hands the body back to the animation in third person): with the base on, an authored move still carries the
  animated head away and the anchor still decides.
- Console (every game): `mevr body base [on|off|auto|status|relearn|legs animation|base]`; heartbeat `body base: applied (N of N
  ticks applied), legs weight, speed, written, bones, floor shift`; snapshot `"mod"."bodyBase"`.

### 9.4 The measure

- `python tools/skeleton-audit.py --still <trace.csv ...>`: each traced bone's extent against the drawn `Head` over a still
  player's trace (`mevr camera trace <s> <label>` under a replayed `make-walk-recording.py --plan stand:600`); limits 0.5 cm for the
  spine, collars and neck, 1 cm for the hips and ankles while standing; with the pawn moving only the upper body is judged. Exit 1
  on a breach.
- `tools/scene_audit.py`'s `authored-motion` (severity 2, live wherever records are written): over the settled records whose
  `gripsInHead` stay within 2 cm, the drawn chest's extent against the drawn head above 0.5 units. Tests in
  `tests/SceneAuditTests.py`. Not ABSOLUTE while the base is off by default.

### 9.5 Runs on the fake headset

**ME2**, on foot (session `%LOCALAPPDATA%\MEVR\sessions\20261121-004345-792-LE2-nas2-le2`, Save 4, Freedom's Progress; a still
replay, `mevr body base on|off`, `mevr camera trace`; traces `camera-trace-2026-11-21_00-5*-base*.csv`):

| stretch | Chest2 vs Head | ankles vs Head | verdict |
|---|---|---|---|
| standing, base on | 0.01 cm | 0.01 cm | no authored motion |
| standing, base off (the broken run) | 8.57 cm | 32-38 cm (a fidget) | authored |
| pistol drawn, standing, base on (grip learned) | 0.00 cm | 0.01 cm | no authored motion |
| shots every 1.5 s, base on | 0.79 cm (0.29 against the pelvis) | 1.07 cm | over, by our solves: the whole body moves 1.08 cm against the head rigidly (the gun kick's hand goal shrugs the collars, 0.54, and leans the torso), no animated bone |
| shots, base off | 7.11 cm (4.11 against the pelvis) | 13.3 cm | authored |

The replayed stick walk didn't move the pawn in that run (0 u/s in the walk trace): walking was not measured on ME2. The
snapshots of that spot are too dark to judge a pose (`2026-11-21_00-56-57-176`, `00-57-14-274` looking down, `00-58-49-043` drawn).

**ME3**, on foot (session `%LOCALAPPDATA%\MEVR\sessions\*-LE3-nas2-le3`, `John_12_Vanguard_021024_46e6e39\Save_0090` with the docking
officer's position 3 to stand in the Citadel's docks, lit; traces `camera-trace-2026-11-21_01-1*-base*.csv`). The skeleton
`HMM_ARM_CTHk_MDL` learned in 0.13 s of the first still stand (saved, `LE3-BIOG_HMM_ARM_CTH_R.CTHk.HMM_ARM_CTHk_MDL.pose`).

| stretch | Chest2 vs Head | ankles vs Head | verdict |
|---|---|---|---|
| standing, base on | 0.11 cm | 0.14 cm | no authored motion |
| standing, base off | 7.80 cm | 18.8 cm | authored |
| walking with the stick, base on (14 u/s in the trace: its start) | 0.05 cm | (legs not judged: the game's cycle) | no authored motion above the hips |
| physical crouch at the owner's floor (`--stand-eye 1.75`, eyes 1.15 m), base on | 0.27 cm | 0.50 cm | no authored motion |
| the same crouch, base off | 8.06 cm | 25.5 cm | authored |
| pistol drawn, standing, base on (grip learned) | 0.01 cm | 0.01 cm | no authored motion |
| shots every 1.5 s, base on | 0.74 cm | 1.01 cm | over by our solves (collars 0.51: the gun kick's goal), as on ME2 |
| shots, base off | 4.17 cm | 16.3 cm | authored |

Snapshots (looks; none shows a broken pose): `2026-11-21_01-10-47-493` (standing, base on: both hands on the controllers, the
forearms in their sleeves), `01-10-59-576` (looking down 70 degrees: the jacket and forearms, no gap), `01-11-27-757` (standing,
base off: the same picture), `01-12-09-116` (walking out of the door: the boots under the view), `01-13-58-747` / `01-14-24-872`
(the crouch, base on / off: the same picture). A crouch replayed **without** `--stand-eye` (`01-12-45-174`) puts the view 0.6 m
under a standing body (the floor sample stays at standing, so posture never sees a crouch and nothing lowers the body): the eyes
inside his own chest, a black band over the lower half of the picture; that is the replay's, not the base's (the stand-eye
recording is the real crouch).

**ME3, Purgatory's drink, held in the world** (the authored drink with `mevr action off`; `mevr setloc 0 -17549 -2078 -176700`,
`conversation-world.ps1 -Game LE3 -Start fire:Engine.SequenceOp:Drinking.SeqAct_Teleport_0 -StartInput 0 -Hands chest -Stances`;
the first fire after the setloc started nothing, as in Phase 1; the second held moment 2 for 10.8 s):

- Base on (`convo-nas2-drink-baseon-011640`): **0 findings**; every record's `player.hands.chestInHead` the same to 0.01 units
  ((-1.57, 25.85, -0.25) in all 9) with the controllers still; `the player's head drove Shepard's body for 10.8 s (his drawn head at
  most 0.33 m from the eyes), hidden 0 times`; snapshot `2026-11-21_01-16-53-743` (first person over the bar, the glasses on it,
  Shepard's hands at the bottom of the picture).
- Base off, the broken run (`convo-nas2-drink-baseoff-011742`): **1 finding, `authored-motion`: his chest moved 10.4 units against
  his head with the controllers still** (the matinee's drink in his spine and neck).
- Moments this lane: ME3 2 held (both drinks), 0 to the 3D screen (a first fire that started nothing not counted); ME2 0 held
  (Kasumi's `Drinks.SeqAct_Interp_3` fired from Save_0036 three times started no moment this run: not measured; Freedom's
  Progress was on foot only).

**ME1**, on foot (`tools/fake-headset-session.ps1 -BuildDir build-trilogy`, the career's own quicksave at Noveria's port; sessions
`%LOCALAPPDATA%\MEVR\sessions\2026-11-21_01-19-03-nas2-le1` and, after the planted feet's fix, `2026-11-21_01-24-32-nas2-le1b`).
`HMM_ARM_MEDb_MDL` learned in 0.08 s of the first still stand.

| stretch | Chest2 vs Head | ankles vs Head | verdict |
|---|---|---|---|
| standing, base on, first run | 0.00 cm | **2.86 cm** (both ankles alike, the pelvis 0.00) | the planted legs (`Leg::planted`, requested with the crouch lift) moved each ankle by the torso's `feetCorrection`, Root's animated sway, onto the base's still feet: fixed in `engine/BonePose` (the correction scaled by `1 - legs weight` under the base; commit 568b7dc2) |
| standing, base on, after the fix | 0.01 cm | 0.01 cm | no authored motion |
| standing, base off | 1.10 cm | 1.14 cm | authored (ME1's idle moves less than the sequels' here) |
| walking with the stick, base on (first run, 45 u/s) | 0.05 cm | (the game's cycle, not judged) | no authored motion above the hips |
| physical crouch (eyes 0.6 m down), base on | 0.00 cm | 0.82 cm | no authored motion |
| pistol drawn, base on | 0.00 cm | 0.00 cm | no authored motion |
| shots, base on | 0.70 cm | 0.97 cm | the whole body against the head 0.97 cm rigidly (the pelvis 0.97): our solves, as on the sequels |
| shots, base off | 1.09 cm | 3.59 cm | authored |

Snapshots: `2026-11-21_01-21-06-149` (standing at Anoleis's desk: both gloved hands on the controllers, the forearms' armour whole),
`01-21-15-162` (looking down: the N7 chest plate and both arms, no gap or tear), `01-22-13-527` (after the walk to the desk).

### 9.6 The verdict on the default

The brief's rule: `[Body] basePose` ships on if and only if the still-player measure shows the authored motion gone and the
snapshots show no broken pose on all three games.

- Standing, drawn, crouched and walking (above the hips) under 0.3 cm on every game against 1-9 cm without the base (ME1's idle is
  the quietest); ME3's held drink 0 findings against `authored-motion` 10.4 units without.
- The shots' residual (0.6-1.1 cm against the head on all three) moves the whole body rigidly against the head (the pelvis as much as
  the chest, 0.3 cm chest-to-pelvis on ME2): the torso solve and the collars answering the gun kick's hand goal and the body's turn,
  not an animated bone. `skeleton-audit.py --still` flags it because it judges against the head; it is no authored motion.
- Snapshots: ME1 and ME3 lit and whole (hands on the controllers, the forearms and chest intact looking down); ME2's on-foot spot was
  dark, its crew deck (`2026-11-21_01-01-51-304`, base on) shows the hands where the controllers are and nothing broken.

**Decision: on by default** (`[Body] basePose = 1`, commit 5beb4874; `0` turns it off, `mevr body base off` for a session). ME1's
regression set ran once after it (section 9.8).

### 9.7 Left

- C1 (the anchor): with the base on, a move that carries his animated head 0.75 m from the view (ME2's vault, a cut in a moment)
  still hands the body to the animation for its length. Building it means telling the anchor "the view is the player's" apart
  from a third-person or cutscene camera (`hand_targets::Current`); with the base the body under the view is the right answer
  whenever the camera is the player's.
- C3 (the Mako's torso, ME1): `DriveSeated` still keeps the animation's torso; a seated base is `game/BodyBase`'s learning on the
  driver's mesh while seated (the seated request has no torso solve yet).
- The ARDY neutral stand per game (section 9.3's commands); the learned frame is in use.
- ME2's walk (the replayed stick didn't move the pawn at Freedom's Progress) and Kasumi's bar (the drink's matinee started no moment
  from Save_0036 this run); ME3's walk was measured at its start only (14 u/s).
- `skeleton-audit.py --still` judges against the head only; a second column against the pelvis would separate our solves' rigid
  answers (shots) from bones that move inside the body.
- `authored-motion` is severity 2, not ABSOLUTE yet: it needs a set's run with the base on to show it never fires on our own solves.
- The look in the headset (notes/headset-checklist.md section 2's first line).
- `exploreStance`'s upper body is superseded by the base; the setting stays (off) until the owner's headset look.

### 9.8 ME1's regression set, once after the batch (base on by default)

`tools/conversation-audit.ps1 -IgnoreSlot` (build-mono with commit 5beb4874; session `%LOCALAPPDATA%\MEVR\sessions\
2026-11-21_01-30-17-audit`): the base learned file loaded at the first scene (`saved ...LE1-BIOG_HMM_ARM_MED_R.MEDb...pose`) and
applied on every tick after it. 16 scenes, 5 findings, 6 "regressions" against the baseline (not rewritten):

- `authored-motion` in `sta30_girard_dlg` (the chest 2.3 units against the head over the settled records) and `sta20_zabaleta_dlg`
  (1.2 units): new, since the rule is new. The base was applied throughout, the eyes and the controllers still in the records; the
  chest's x and z wander 1-2 units from line to line. **Cause not found**: not the walk (the eyes don't move), not a learning gap.
  Candidates to check next: a record taken in a tick whose pose the writer didn't write (the hands JSON reads the drawn
  `SpaceBases` in the mod's tick), or a bone between the top of the spine and the head that the base's groups leave to something
  else in a held conversation. ME3's held drink, for comparison: the chest still to 0.01 units under the base, 10.4 units without.
- `squad-behind` in Zabaleta and `looks at his body 0 -> 1` in Girard: both in NAS1's run of 2026-11-20 too and gone on its rerun
  (run-to-run variance, section 8.7).
- `moment_CD_LAV70_06_Liara_Intro`: `Shepard's head from the eyes None -> 0.1 m` (a value where the baseline had none: NAS1's).
- `lav70_asariscientist_dlg`: faces off the eyes, median 13 -> 20 degrees (people's faces; the base doesn't move people).
- `face-off-you` in Benezia (88 degrees) and Udina at the Spectre induction (77, staged: minor): the baseline's own.

## 10. Phase 3 items 16-17, built (lane NAS3, 2026-11-21)

The owner's answers Q3 (a) and Q4 (a) of section 6, on every game they apply to. Commits: `061adbd3` (the acted-on table, the
sequels), `7247c1e4` (the knockdown, the sequels), `d69a2ce4` (ME3's roll), `2dde783f` (ME1: both, and its host's dip).

### 10.1 Held scenes where someone acts on him: the 3D screen, by the census kind (B7, Q4 (a))

- **The table, generated:** `tools/acted-on-scenes.py table <le1, le2, le3 scans> --write` writes `src/core/vr/ActedOnTable.inc`
  from the hands census's scans (research/74 section 1's commands; the scans are game data, `scratch/hands-census/`). Every scene of
  the census kind `other-actor` (high and medium confidence: the census gives none of them low): per game the **conversations** with
  at least one such line (the key is `cw::ConversationKey`'s: the line matinees live in `<name>_D.Node_Data_Sequence`, ME1
  `<name>_N`, the conversation is `<name>_D.<name>_dlg`; every key was checked against the scans' conversation records, 0 missing),
  and the **level matinees** (package and path, matched as the scene actions' table matches). ctest `mevr-acted-on-table`
  (`tests/ActedOnTableTests.py`) regenerates `tests/data/acted-on-synthetic.inc` unchanged from synthetic scenes and checks the
  committed table's form (sorted blocks, the counts line); `tests/ConversationWorldTests.cpp` checks the lookups
  (`cw::OthersActOnPlayer(name, game)`, `cw::MatineeActsOnPlayer(path, game)`).
- **Counts** (the table's): ME1 17 conversations (53 lines) and 4 level matinees; ME2 65 (166 lines) and 17; ME3 122 (422 lines)
  and 61. Already on the 3D screen by another rule: ME1 2 (set pieces: `end90_saren`, `nor20_empty_locker`), ME2 0 and ME3 0 of
  the presence table's. So **to the 3D screen now: ME1 15 conversations, ME2 65, ME3 122** (in the world mode); of the level
  matinees only those a move track of Shepard's would have held change (the rest were the screen's already: `cw::StepProvisional`'s
  NotOne). With no other actor animating (a damage gesture alone, a fall): lines ME1 10, ME2 12, ME3 29; level matinees ME1 0, ME2 3
  (two are Kasumi's bar's failed pours, `Drinks.SeqAct_Interp_0`/`_1`: Shepard's own `DG_Back` after pouring), ME3 41 (shuttle
  landings' jolts, teleports' impacts). The owner's rule names the census kind, so they are in (question 1 of the lane's report).
- **Whole conversation, not the line:** a conversation shown in the world can't hand one line to the 3D screen and take the next back
  without the opening's placement running again at every switch (the sequels' `gC.skipped` and ME1's `gC.setPiece` are decided once,
  at the opening; the host's dip covers a world-to-screen change, not a re-opening), so **the whole conversation** goes.
  **Superseded 2026-12-02 (the owner: "first person until that line"; report 2026-11-29-173718, Ashley's squad chat always on the
  screen):** the switch is one way, so it needs no re-opening. The conversation is held in the world until the node of one of its
  acted-on lines (an entry begun, or a reply chosen and spoken: `cw::ActedOnLineAt` over the table's `kActedOnLines`, the census's
  line matinee node found among the conversation's `entryIds`/`replyIds`), then the rest goes to the 3D screen under one dip, with
  Shepard (and on the sequels the kept people) put back where the stage had them first. Only a conversation with a line whose node is
  not known still goes whole (`cw::ActedOnWhole`: ME2 4, ME3 2, ME1 none). Details: docs/systems/conversations-world.md "First person
  until the acted-on line".
- **The sequels** (`game/SequelConversationWorld`): at a conversation's start, after the presence table, `acted_on::On() &&
  cw::OthersActOnPlayer(name, kGameNumber)` sets `gC.skipped` (log `conversation world: conversation N (<name>) begins: someone acts
  on Shepard in one of its lines ...: on the 3D screen, the whole conversation`). Moments: `game/ActedOn::PlayingMatinee(game)` (one
  pass over the object table for a playing `SeqAct_Interp` of the table) when a provisional moment would be held (declined: `moment
  N: someone acts on Shepard in this cutscene (<path>...): the 3D screen`) and once a second while one is held (the rest on the
  screen). The status line counts both. `mevr convo actedon [on|off]` (off: the broken run, this session).
- **ME1** (`game/ConversationWorld`, its own commit): the same at the opening (as a set piece, log `convo: someone acts on Shepard in
  one of its lines`) and at the moment's three places (its start with a track, the provisional hold, each second while held); a
  declined cutscene stays declined until its cinematic mode ends (`gActedOnDeclined`, also asked in `MomentMayStart`).

### 10.2 A knockdown on foot: the body hidden under a dip, a pulse in both hands (C4, Q4 (a))

- **The rule** (`core/vr/Knockdown`, `tests/KnockdownTests.cpp`): facts each tick (first person on foot: game mode 0, the
  head-tracked view, the pawn alive; ragdolled; getting up; a custom action done to him). `ActsOnPlayer(class)`: knockback,
  knockdown, stagger, stumble, `Meleed` (a blow taken), ragdoll, grab, takedown, sync (the partner of an enemy's grab), get-up,
  possessed; never his own evade, roll, mantle, ladder, climb, cover slip, melee or heavy melee, nor a flinch (`StandardImpact`).
  Down: both hands pulsed at once (0.25 s at 0.9), a dip (0.12 s in, 0.12 s black, 0.30 s out), the body hidden at its black. Up
  for 0.35 s: a second dip, the body shown at its black. The view out of first person (dead, a cutscene): shown at once, no dip.
- **The facts per game** (`game/Knockdown`): every game `Actor.Physics == PHYS_RigidBody` (10); ME1 `BioPawn.m_eRagdollRecoverState`
  2-4 and `BioPawnBehavior.m_eGetUpState` 1-2 (the behaviour from `BioPawn.m_oBehavior`); ME2 the same get-up and the custom action
  (`SFXPlayerController.CurrentCustomAction` non-zero, then `BioPawn.GetCurrentCustomAction`'s object, its class judged once); ME3
  `BioPawn.m_eGetUpState`, `bPlayerInRagdoll`, `bIsInRagdollRecovery`, `CurrentCustomAction` and the same query. The hide is the
  body mesh's `PrimitiveComponent.SetHidden` (posed each tick while hidden with `ForceSkelUpdate`: ME1's camera hangs on its bones),
  kept as a `ue3::Kept` and shown through `Live()`. "Below the shoulders": the head is hidden in first person already, so the body
  mesh is all of it; armour on meshes of its own and the gun stay [verify in a fight].
- **The dip** is the traversal cue's blink (HostServices v40 `setTraversal`, `plugin/TraversalCue`), sent after the traversal
  module's cue each tick while it runs (one more with 0 ends it). LE1's host draws it since this lane (`HalcyonOverlays`; the
  sequels' already did): host and mod deploy together.
- **Tests without a fight:** `mevr knockdown test <s>` (the facts forced), `mevr knockdown ragdoll <s>` (`BioPawn.InitRagdoll`, then
  `TermRagdoll`), ME2/ME3 `mevr knockdown actions` (the custom actions by id, `*` done to him) and `mevr knockdown start <id>` (ME2
  `SFXPlayerController.DoCustomAction`, ME3 `BioPawn.StartCustomAction` forced). Logs `knockdown:`; snapshot `"mod"."knockdown"`.

### 10.3 ME3's roll from A refused on foot in VR; heavy melee opt-in (A17, Q3 (a))

- ME3's A reaches the game as the pad's A: `PressAction` asks `TryAcquireCover` (refused by posture) then
  `SFXGameModeDefault.TryRoll`, and a tap's `TapAction` asks `TryForwardRoll` (research/le2-traversal.md "A and the stick"). Both
  are script calls without parameters: `game/Le3Traversal` registers CallFunction answer handlers with its observers, which answer
  false before they run (they cancel the reload first) while the view is head-tracked on foot (log `traversal LE3: refused the
  game's TryRoll from PressAction ...`). Our own `mevr traversal evade` calls them through ProcessEvent and is never refused. `mevr
  traversal roll on` lets them through for the session (the broken run).
- **Heavy melee stays opt-in:** checked, nothing changed: `src/mod/Mod.cpp`'s `gMeleeHeavyGestures` is false and only `mevr melee
  heavy-gestures on` sets it (`link.input.chamberHeavy`).
- ME2's vault and ME3's ladders through the base body are a later lane's (after Phase 2's base pose).

### 10.4 In the game (fake headset), and ME1

**ME3** (stretch `%LOCALAPPDATA%\MEVR\sessions\20261121-014523-041-LE3-nas3-le3`, `prep.ps1 -Game LE3 -RendererPreview -BuildDir
<worktree>\build-trilogy`, John_12's `Save_0090`, restored with 0 differences):

- **Khalisah's interview** (`citprs_khalisah2_d_dlg`, the embassies after `mevr convo pick 2`; `mevr instances Engine.SequenceOp
  Khalisah.SFXSeqAct_StartConversation_2`, `mevr activate 0 0` with `mevr convo world on`; input 1 started nothing this time):
  `conversation 1 (... citprs_khalisah2_d_dlg) begins: someone acts on Shepard in one of its lines (the acted-on table ...): on the 3D
  screen, the whole conversation`, at its first tick (before, the presence rule's OthersHidden sent it there only after the opening
  settled); snapshot `2026-11-21_01-58-05-812-left.png`: the director's shot on the screen.
- **The knockdown:** `mevr knockdown test 4`: `knocked down ... (mevr knockdown test)`, `traversal cue: first blink`, the body hidden
  0.11 s later at the dip's black, up after 4.34 s and shown 0.12 s later. Looking down (a replay pitched 55 degrees down):
  `2026-11-21_01-50-50-640-left.png` the hands, arms and chest before, `01-50-58-668` nothing of the body while knocked down (the
  floor, the reticle), the snapshot JSON's `"knockdown": {"down":true,"hidden":true,...}` then `false/false` after. **A real ragdoll**
  (`mevr knockdown ragdoll 3`: `BioPawn.InitRagdoll` returned true): `knocked down in first person (ragdolled (PHYS_RigidBody))`,
  hidden at the black, up 0.6 s after `TermRagdoll`, shown; the pawn back walking at its place. ME3's hub pawn
  (`SFXPawn_PlayerVanguardNonCombat`) has no custom actions (`mevr knockdown actions`: 0), so the custom-action path waits for a
  combat fixture.
- **The roll:** a replay of A with the stick right, then back (`make-walk-recording.py --plan
  stand:2,stick@90+a:0.3,stand:1.5,stick@180+a:0.3,stand:2`, `-Inputs`) under `mevr calltrace 10 tryroll forwardroll pressaction
  tapaction tryacquirecover`: `TryAcquireCover <- PressAction`, `TryRoll <- PressAction`, **`traversal LE3: refused the game's TryRoll
  from PressAction`**; the tap's `TryForwardRoll <- TapAction` refused the same way. The broken run (`roll on`) needs a combat
  pawn with a weapon to show a roll (not run).
- **Moments:** none of the table's 61 ME3 level matinees is in reach of `Save_0090` (they are missions and the Normandy's romance
  scenes); the rule's path is ME2's below.

**ME2** (stretch `...\20261121-015827-947-LE2-nas3-le2`, John_12's `Save_0036`, restored with 0 differences):

- **Kasumi's failed pour** (`Drinks.SeqAct_Interp_0`, after the bar's own `BioSeqAct_BioToggleCinematicMode_0`, as lane ACT2's route;
  `& conversation-world.ps1 -Before @(...)`: through `powershell -File` the array arrives as one line): `moment 1: someone acts on
  Shepard in this cutscene (SeqAct_Interp BioD_Nor_280Kasumi...Drinks.SeqAct_Interp_0: the acted-on table ...): the 3D screen`.
  **The broken run** (`mevr convo actedon off`): `moment 2: a matinee's move track walks Shepard 2.5 s into the cutscene: held in
  first person`.
- **The knockdown:** the forced facts (hidden at the black, shown 0.12 s after up) and a real ragdoll (`ragdolled
  (PHYS_RigidBody)`, ME2's own recovery stood him up after 1.47 s, before `TermRagdoll`). The Normandy's pawn has no custom actions
  either.

**Moments counted this lane:** ME3 0 held, 0 to the screen (none started); ME2 1 to the 3D screen by the rule (Kasumi's pour), 1 held
in the broken run. Conversations: ME3 1 to the screen by the rule (Khalisah), ME2 0 started.

**ME1** (fake headset, `tools/fake-headset-session.ps1`, build-mono of this lane's tree; the ASI's stamp reads
`0.4.0+8aff684d37-dirty`: the configure's commit, the code this lane's):

- **The knockdown** (session `%LOCALAPPDATA%\MEVR\sessions\2026-11-21_02-19-05-nas3-me1-kd`): the forced facts (hidden 0.11 s after,
  shown 0.12 s after up) and a real ragdoll (`ragdolled (PHYS_RigidBody)`, then ME1's recovery `m_eRagdollRecoverState 3` kept him
  down until 4.56 s, shown under the dip); **LE1's host drew the blink** (`traversal cue: first blink`, 226 frames in 14 s).
- **The regression set** (`tools/conversation-audit.ps1 -IgnoreSlot`, session `2026-11-21_02-02-41-audit`): 16 scenes, 2 findings
  (Benezia's `face-off-you`, the induction's one, both in NAS1's run too), 3 against the baseline: Liara's intro moment `Shepard's
  head from the eyes None -> 0.1 m` (NAS1's same: a value the baseline never measured), Girard `looks at his body 0 -> 1` (NAS1's same)
  and Liara's `faces off the eyes, median 13 -> 22 deg`. **Run again alone** (`-Only lav70_asariscientist_dlg,sta30_girard_dlg`,
  `2026-11-21_02-21-48-audit`): Liara's clean against the baseline, Girard 0 findings, still `looks at his body 0 -> 1` against the
  baseline, and a 0.72 s flash of the 3D screen at Girard's start that the full run didn't have. None of the 16 scenes is in the
  acted-on table and neither log has a `knockdown:` or `someone acts` line: no regression from this lane (the baseline not rewritten).
- ME1's objects (LE1 mod, against this lane's base build of `8aff684d`, non-debug sections without `.chks64`): 211 identical;
  `ConsoleRequest`, `Mod`, `ReflectCheck`, core and game `ConversationWorld` differ by this lane's code; `ActedOn`, core and game
  `Knockdown` new. The LE1 host gains `TraversalCue` (the blink).

## 11. Phase 3 items 15-16: seats and whole-body traversal, built (lane SEAT1, 2026-11-21)

The owner's answers Q2 (a) and Q3 (a) of section 6. Commits: `1dbdf84a` (the shared rule, the base pose's seat frame, the
traversal body, the sequels), `8ce5d9a2` (ME1's conversation world), `3b4e7fc0` (the head relative to the pawn's place, both),
`569dbb29` (traversal: only floor moves), `ef2d1441` (the vault's slide keeps its limit), `81ae4426` (arm IK drives a seat in a
cinematic mode; the teleport guard), `922d415f` (the guard at 4 m; a second's quiet after a cut).

### 11.1 The seat rule: `cw::StepSeatPlace` (core/vr/ConversationWorld, `tests/ConversationWorldTests.cpp`)

The old rule, `cw::StepSeat` (research/69 item 43), moved the held view toward Shepard's authored head at up to 1 m/s while he sat
down and got up: the view rode the animation. The new one moves nothing while he moves:

1. **Standing** (`SeatPhase::Standing`): his head above his pawn's place (`h`, from the pose *before* the base: ME1 `MarkHeadOf`,
   the sequels `ShepardSceneHead`, both through `arm_ik::AnimatedHeadComponent`) of 70 units or more, not crouched, learns his
   standing height (smoothed by 0.1) and where his head is.
2. **Sitting down** (`SittingDown`, `SeatPlaceStep::began`): `h` 15 units under that (under 62 without a standing sample). Nothing
   moves; the stick, the eye height (`StepEyeHeight`) and the head drive stand down (`cw::SeatHolds`). Standing again (8 units
   under standing) before it settles undoes it (`undone`, nothing moved).
3. **The cut down** (`SeatCut::Down`): his head still (within 1.5 units for 0.4 s), or 2.5 s after the sit-down began. The move is
   `scale` times his head's move since he last stood, **relative to his pawn's place** (`head - Location`: a teleport under the
   game's black, a ride or a stage placement in between moves the view by its own rule, never twice). The caller adds it to the
   held place and dips from black (ME1 `++gC.cut`, the sequels `++gCutSerial`).
4. **Seated** (`Seated`): `cw::SeatedBody` true; his head 10 units over where it sat begins **getting up** (`GettingUp`; sitting
   back under half of that is `undone`).
5. **The cut up** (`SeatCut::Up`): back at standing height and still (or 2.5 s there): the move back, a dip, `Standing`.
6. **Guards** (both found on ME3's knock-out drink, 11.5): a head more than `maxFlatUnits` (400) flat from his place is no step (the
   mesh not yet moved after a teleport under the black: one tick read 66 m and the first build moved the view 66.6 m); nothing new
   begins within `cooldownS` (1 s) of a cut (the black move back to the bar read his head down and up for half a second).

`cw::SeatScale(eyeM, unitsPerMeter, standAboveFloor)`: the player's standing eye (the host's `view.stageEyeM`: the floor lock's eye;
for a seated play position, research/25 section 11, the standing reference plus the live motion) over his standing head above the
floor (`standUnits` plus the cylinder's `CollisionHeight`), clamped 0.7..1.4, 1 when unknown (the fake headset reads no standing
eye). So the view lands at the player's own seated eye height: his seated head height times the player's size.

### 11.2 The seat's frame (`core/ik/BasePose`, `game/BodyBase`)

- `BodyAwayState` (game/ConversationWorld.hpp) carries `seatCapture` (sitting down), `seatedBody` (cut down to cut up) and
  `seatSerial` (which seat). ME1's `BodyAway()` and the sequels' fill them from the scene's `SeatPlaceState` (the moment's or the
  conversation's).
- `game/BodyBase::Fill`: while `seatCapture` (and at the first `seatedBody` tick of a seat) the writer captures each call's animated
  pose (`Request::basePose.capture`); at the first `seatedBody` tick the capture (the pose the game sat him in, the call before
  the cut) becomes the seat's frame (log `body base: seat 0x...: the hips and legs hold the frame the game sat him in`).
- `ik::base_pose::Seated(standing, seat, groups)`: the standing base for Upper, Arms and Grip, the seat's capture for Root, Hips and
  Legs. Applied with `Weights::legs = 1` and **`Weights::rootPlace = 1`** (new: the body's root keeps the seat's place in its
  parent's frame, not the animation's, so the hips stay in the seat while the get-up plays underneath). Tested
  (`TestSeatedFrame`: the hips within 1 unit of where they sat under an animation standing up, the spine the standing base's).
- `game/BodyFollow`: with `seatedBody` the whole body neither slides (`maxBodyShift 0`), turns (`bodyTurns`) nor crouches; the
  spine alone leans and twists his head to the player's (mode `first person: seated (the seat's frame; ...)`).
- `game/ArmIk`: a seat (`seatCapture || seatedBody`) keeps the view's frame (the anchor's first person) on every game: on the
  sequels the sit-down's head 0.4-0.5 m under the standing view would have crossed the 75-unit third-person threshold and handed
  the body to the animation. And `OnFoot()` admits a seat: the head drive stands down while he sits, so in a moment's cinematic
  mode (8) arm IK had stopped (`arm IK: not on foot`) and the seated body was the animation's, under the old rule too.
- Console (every game): `mevr convo seat [place|follow]` (follow: the old rule for the session, the broken run); the status names
  the phase, the seats and the view's moves. Logs `convo: ... Shepard sits down ...: the view stays until he is in his seat`,
  `... Shepard is in his seat ...: the view goes down in one move under a dip (D m, Z m down, scale S); his body takes the seat's
  frame (seat N)` (ME1 `convo:`, the sequels `conversation world: conversation|moment N:`).

### 11.3 ME1

ME1's seats are only in conversations shown in the world (experimental, off by default): `game/ConversationWorld`'s `StepSeat`
dispatches to the place rule (`StepSeatFollow` is the old body, `mevr convo seat follow`); `MovePlayer`, `StepEyeHeight`, the head
drive and `BodyAway` ask `SeatHoldsStick()` / `SeatHolding()`. ME1's objects (LE1 mod, build-trilogy against this lane's base
build of d60bd090, non-debug sections): 213 identical; `ArmIk`, `BasePose`, `BodyBase`, `BonePose`, `Mod`, core and game
`ConversationWorld`, `BodyFollow` differ by this lane's code, `HandContact` by `engine/BonePose.hpp`'s `Leg` (one field).

### 11.4 Whole-body traversal (Q3 (a)): ME2's vault through the base body

- `body_base::TraversalBody()`: the base on, `game/traversal::FloorMoving()` (ME2's vault and climb from the custom action's start to
  its view's hand-back; ME3's staged requests, off by default), and `mevr body base traversal on` (the default; `off` the broken run).
- Through it: arm IK keeps the view's frame (section 7.9's C1 for traversal: the vault's pose carried his animated head 75-104 units
  from the view for 0.7 s and the anchor handed the whole body back to the animation); `game/BodyBase` gives the base's legs whatever
  the root motion's speed (weight eased at 20 a second); the body follower's slide keeps its on-foot limit (below); arm IK tucks both legs toward the pawn's floor: `Leg::stand` with **`Leg::floorZ`** (new, engine/bone_pose: the floor
  in component space, `player::FloorLockSample().floorZ` under the view; the ankle at `floorZ + floorUp`, never above 0.35 of the
  leg under the hip). The view stays the traversal module's (level by the floor lock's `MoveHold`); the custom action, its root
  motion and its end notify (`BodyStanceAnimEndNotification`) are the game's, untouched.
- Log `body base: a traversal move: the base body through it, the legs tucked toward the pawn's floor` and `... is over`; the
  heartbeat counts the ticks (`N in a traversal move`).
- **The slide keeps its on-foot limit** (`ef2d1441`): with no limit the landing's 1.1 m root-motion drop bent the body 30 units
  against the head for 10 frames, with the limit 21 (as with the switch off).
- ME3's ladders: `game/Le3Traversal`'s ladder request is staged and off by default (research/le3-traversal-adapter.md "Exact
  protected native probe": never run), and no ladder is in reach of the fixtures' saves; the same `TraversalBody()` covers it once a
  ladder runs (`traversal::FloorMoving()` delegates to Le3Traversal; its rolls are left out).

### 11.5 In the game (fake headset)

**ME2, the vault** (stretch `%LOCALAPPDATA%\MEVR\sessions\20261121-040127-153-LE2-seat1-le2`, Save 4, `vault.ps1 -Runs 2 -Holster
-Snapshots`, then by hand `mevr traversal place CoverLink_10 0 0.25` + `mevr traversal go` under a replayed head pitched down,
`mevr camera trace 5 vault-<on|off>`; restored, 0 differences):

- Two vaults by the double A (`vault-040245`): `body base: a traversal move: the base body through it ...` at the custom action's start
  and `... is over` at its end (66 of 254 ticks in a traversal move), `torso: ... (first person: the base body through a traversal
  move) ... body slid 0.38 m; Shepard's head 0.01 m from the head's pivot`; both wrists within 0.15 m of the controllers in 157 of 157
  and 162 of 162 ticks (max 0.09 m); the vault 0.84 s, the pawn 2.24 m on and 1.12 m up, the view level (camera bob 0.008 m).
- **The anchor no longer handed the vault to the animation on today's main, with or without this lane** (no `body anchor: third
  person` during any vault, switch on or off): since the floor lock's `MoveHold` (research/le2-traversal.md, 2026-11-16) the view's
  height is the player's and only the flat distance counts. So Phase 2's base already covered the upper body through the vault, and
  this lane's path adds the forced base legs, the explicit tuck and the mode; the measured difference is small.
- Camera traces through a vault (`%LOCALAPPDATA%\MEVR\camera-trace-2026-11-21_04-05-45-vault-on.csv`, `04-06-22-vault-off`,
  `04-09-18-vault-on` with the slide's limit): the chest, neck and collars against the head **constant to 0.1 units through the climb**
  (pelvis to head (0.9, -66.8), chest to head (-2.5, -26.5) units in every row from the start to the top: the base, no animated bone);
  the ankles tucked from 92 to 22 units under the pelvis (switch on and off alike: off, `crouchBody`'s lift does the same tuck); and
  **one transient of 10 rows (0.1 s) at the landing step** (the pawn drops 1.12 m in three frames): the pelvis 0.2-0.3 m toward the
  head, the chest bent (extent 21 units with the slide's limit, 30 without it, 21 with the switch off). `skeleton-audit.py --still`
  reports AUTHORED MOTION over the stretch because it judges the tuck and that transient against the head; neither is an animated
  bone. **Left:** the landing's transient (the body follower against a 1.1 m drop in three frames).
- Snapshots mid-vault (the game paused 0.4 s in, `mevr traversal pause 0.4`): `2026-11-21_04-05-27-719` (switch on) and `04-06-05-912`
  (off), 45 degrees down: both forearms on the controllers over the barrier, the same picture; `04-10-15-903`, 75 degrees down: the
  chest and both arms whole over the barrier.
- **No ME2 seat was reached**: none of the FPC lanes' ME2 fixtures seats Shepard (Kasumi's bar leans him on the counter; Tali's
  reintroduction is a cutscene stand-in).

**ME3, Purgatory's knock-out drink** (stretch `...\20261121-041134-702-LE3-seat1-le3`, John_12's Save_0090, `mevr convo pick 3` to
Purgatory, `conversation-world.ps1 -Game LE3 -Start fire:Engine.SequenceOp:Drinking.SeqAct_Teleport_0 -StartInput 0 -Hands chest
-Stances -Pitch -20` with `mevr action off`, 5 s on foot between fires; restored, 0 differences). The third drink of a series is the
knock-out: the game's black moves Shepard 81.66 m to a corridor by the docks, where he **wakes sitting on the floor** (the "booth" of
research/75 section 6 is this floor seat), 19 s, then back 10 m and up.

- The first build (before `81ae4426`) took the seat from a stale head (`the view goes down ... 66.60 m`), and arm IK stopped in the
  cinematic mode (`arm IK: not on foot`): both fixed.
- After the fixes (`convo-k31-044853`, moment 3): `under the game's fade to black the script moved Shepard 81.66 m: the view goes with
  him`, `Shepard sits down (his head 0.62 m above his place, 0.77 m standing): the view stays until he is in his seat`, 0.56 s later
  **`Shepard is in his seat (his head -0.18 m above his place): the view goes down in one move under a dip (0.98 m, 0.96 m down, scale
  1.06); his body takes the seat's frame (seat 1)`**, `body base: seat 0x30001: the hips and legs hold the frame the game sat him in
  (the call's pose this tick)`; 19 s seated; at the black move back `Shepard gets up`, 0.58 s later **`Shepard is up ...: the view goes
  up in one move under a dip (0.97 m, 0.95 m up, scale 1.00); his body stands again`**. The log then flickered `sits down` / `stood up
  again` for 0.4 s (no cut, nothing moved): the cooldown (`922d415f`, unit-tested) is built for it, not rerun in the game.
  `findings: 0` over 21 records from above.
- Snapshot `2026-11-21_04-49-28-679-left.png` (seated, the head 20 degrees down): first person at floor height in the corridor,
  **Shepard's legs stretched out in front, still (the seat's frame), both hands on the controllers**, Mordin by the door;
  `04-49-23-646` and `04-49-37-557` the same seat.
- Drinks 1 and 2 of that series (`convo-k21-044647`, `convo-k22-044744`): held, 0 findings, no seat.
- **Moments this lane:** ME3 about 19 held (drinks and three knock-outs over two loads and two hot reloads; the module's counters reset
  at each), 2 not from the player's view (fires within 3 s of a moment's end), 0 to the 3D screen. ME2 0 (the vault only).
- **ME3's ladders:** not run (no fixture; 11.4).

**ME1, the dancer's seat at Chora's Den** (`tools/fake-headset-session.ps1 -BuildDir build-trilogy`, session
`%LOCALAPPDATA%\MEVR\sessions\2026-11-21_05-06-23-seat1-me1`, `conversation-launch.ps1 sta60_stripperseat -World on` from the career's
quicksave aboard the Normandy, the place rule, then `mevr convo seat follow`; saves restored): **not reached**. The launcher started
the conversation while Shepard stood 141 m from the dancer's seat and fell through an unloaded chunk (his pawn dropping 1 m a tick),
so the presence rule put the scene on the 3D screen (`no place for the player in this scene`) both times and no seat began. The rule
is the sequels' core (unit-tested); ME1's seat in the game waits for a run that streams Chora's Den first (research/69 item 43's
route, or the launcher with the chunk's volume touched before the start).

**ME1's regression set, once after the batch** (`tools/conversation-audit.ps1 -IgnoreSlot`, build-mono at `922d415f`, session
`%LOCALAPPDATA%\MEVR\sessions\2026-11-21_05-14-07-audit`): 16 scenes, 4 findings, 6 "regressions" against the baseline (not
rewritten), **the same as NAS2's and NAS3's runs**: `authored-motion` in Girard (2.3 units) and Zabaleta (1.2 units: section 9.8's
open cause), Zabaleta's `squad-behind`, Girard's `looks at his body 0 -> 1`, Liara's intro `None -> 0.1 m`, the asari scientist's
faces median 13 -> 21 degrees; Benezia's `face-off-you` (the baseline's own); a 0.03 s flat-panel flash at Opold's (gm 7). **The seat
rule ran in one of them:** `sta60_wrex_at_fists_dlg` (Chora's Den) opens with Shepard's head 0.56 m above his place, `Shepard sits
down ... is in his seat ...: the view goes down in one move under a dip (0.00 m ...)` (no standing sample: the opening cut to him
already low, so nothing moves), 12.6 s later `Shepard gets up`, `Shepard is up ...: the view goes up in one move under a dip (0.30 m,
0.30 m up)`; that scene clean (6 records). **Open:** its seat frame was logged only at the get-up tick (`body base: seat 0x1` at
12.6 s), so for those 12 s the seated legs were the base's standing legs, not the seat's frame; cause not found (the capture did not
match the request's mesh until then, or arm IK did not fill the base in the opening's held view) [verify with `mevr body base status`
during the scene].

## 12. One seated body for the Mako and every seat (lane SEAT2, 2026-11-21)

### 12.1 The owner's report

The owner's headset run, 2026-11-21 10:49, ME1, Chora's Den, the dancer's seat (`sta60_stripperseat_dlg`, a seated scene by
`cw::IsSeatedScene`, `[Cinematics] conversations = world`; the owner plays seated, calibrated 1.87 m standing): "my body didn't
correspond to my head, it was using Shepard's sit". Their snapshot `%LOCALAPPDATA%\MEVR\snapshots\2026-11-21_10-49-17-364`: his
N7 shoulder and the back of his head fill the lower half of the view, the eyes behind and above him. Then (the coordinator's
wording, the owner's "yes please"): **one seated body for the Mako and every seat on the three games**: the hips on the seat
directly under the player's real head (the head bone a few cm behind the eyes, as in the Mako), the legs to the floor by leg IK,
the arms the controllers, the spine and head following the player's head; only the seat's height and place come from the game,
never the game's sitting pose.

### 12.2 Why the body sat apart from the head (the owner's log and snapshot)

`Logs\LE1MEVR.prev.log`, the seat at 10:46:55-10:47:25 (the 10:49 one the same):

- 10:46:56 `Shepard sits down (his head 0.61 m above his place, 0.76 m standing)`; 10:46:57.6 `Shepard is in his seat (his head
  0.45 m above his place): the view goes down in one move under a dip (0.87 m, 0.29 m down, scale 1.15)`; `body base: seat 0x1:
  the hips and legs hold the frame the game sat him in`.
- From then every 2 s for the whole scene: `torso: head off the view (first person: seated (the seat's frame; ...)): ... bend 35
  deg; ... body slid 0.00 m; Shepard's head 0.21-0.23 m from the head's pivot`.
- The snapshot's `mod.torso.result`: `bendDeg 35`, `headFromPivotM 0.215`, `bodySlideM 0`; `mod.bodyBase.why "applied, seated
  (the seat's frame)"`; the player's head 22 degrees off the body's forward.

Three things together:

1. **The hips and legs were the game's sit** (section 11.2's seat frame: Root, Hips and Legs from a capture of the authored pose),
   held where the game sat him.
2. **Nothing put them under the player's head.** With `seatedBody` the body follower neither slid (`maxBodyShift 0`) nor turned
   the body; the view's cut (`cw::StepSeatPlace`) moved the view by `scale` (1.15) times his head's drop relative to his pawn,
   so the eyes landed where a 1.15-times-larger Shepard's head would be in that sit, plus the player's own seated posture and lean:
   0.82 m flat from where the view stood, nowhere near the authored head's place.
3. **The spine alone had to reach, and stopped at its limit**: 35 degrees (the on-foot `maxBendDegrees`), the head bone 0.21-0.23
   m short of the pivot (the pivot is `ik::HeadPivot`: 0.09 m behind and 0.10 m under the eyes), so the eyes stood about 0.3 m
   behind and above his head bone: his shoulder and the back of his head ahead and below, as in the picture.

The Mako never had this: `game/CockpitProbe`'s `PlaceDriver` moves the driver's actor every camera update so the hips sit on the
cockpit's H-point slid back until the head bone is 0.10 m behind the cockpit's eye (at most 0.25 m back), and `arm_ik::DriveSeated`
poses the legs to the layout's heels and knees and the hands to the controllers.

### 12.3 The fix: `core/ik/SeatedBody` (MIT, `tests/SeatedBodyTests.cpp`)

- `SlideBack(hPoint, hips, head, behind, maxSlide)`: the Mako's hips, PlaceDriver's own formula moved into the core (the same
  operations in the same order; the test compares it with the old formula bit for bit over 1,600 cases). `kHeadBoneBehindEyeM`
  0.10, `kSlideBackM` 0.25.
- `PlaceHips(HipsInput)`: a game's seat. The body stays where the seat holds it (the seat's place and height) and moves only as
  far as the spine needs: the bottom spine joint goes to the nearest point from which the goal (the head pivot) is within
  `kReachToleranceM` (0.01 m) of the spine's reach. A head on the spine's arc (a lean) moves nothing; a head ahead at the upright
  height (the player scooted) takes the hips under it; a head lower than the upright spine reaches (ducking, slouching) takes the
  hips back along the line from the head, so the spine leans down to it; a head above the whole spine (the player stood up) lifts
  the hips up to `maxRise` off the seat (what both legs allow, straightening to 0.95 of their length with the feet on the floor).
- `SeatedLeg(LegInput)`: the leg from the hip to the floor along the hips' facing: `Chair` (the shin straight down, the thigh
  tilting down for a high seat), `Folded` (a seat lower than the shin: the knee up over the hip, the foot on the floor ahead;
  the floor itself), `Hanging` (the floor out of reach: nearly straight, a little ahead). Each knee exactly a thigh from the hip
  and a shin from the ankle.

Wired, every game (one path: game/BodyFollow, game/ArmIk, game/BodyBase and engine/BonePose are shared):

1. `ik::base_pose::Seated` takes **only the body root's place** from the seat's capture (where and how high the game sits him);
   its turn, the hips and the legs are the standing base's. `Weights::feetOnFloor` (new) is off on a seat (the base's lowest bone
   is not put on the animated floor: the legs are leg IK's). Before the frame is taken (a call or two) the same without
   `rootPlace` (the hips where the animation seats him).
2. `TorsoGoal::seated` (game/BodyFollow's seated branch): `PoseTorso` applies the body's turn (the hips turn what the spine's 30
   degrees can't: the player's facing, not the authored sit's, which faced the pawn's way round), then `PlaceHips`, then the lean,
   bend up to `ik::kHeadDriveBendDegrees` (80), tilt free. **The lean is refined for a seat only** (on foot exactly the single
   solve as before): the shoulders' aim turned until the head bone itself points at the goal, and the placement redone with the
   reach the curved spine really has (61.8 units upright, 55-58 leaning 25-38 degrees: the first tests left the head bone 9-15
   units off), up to 20 rounds, ending under 0.2 units. Results: `TorsoResult::hipsFacing`, `seatRise`, `seatGap`.
3. `engine/bone_pose` `Leg::seated` (game/ArmIk sets it for both legs whenever the torso is seated, with or without hand
   targets): after the torso, `SeatedLeg` from the posed hip to the animated pose's floor (moved with the body's rise, as
   `Leg::stand`'s) plus `floorUp`, then the two-bone IK with the knee as its pole. `TorsoGoal::seatMaxRise` from both seated
   legs. `LatestSeatedLegs()` for the measure.
4. The Mako: `PlaceDriver` through `SlideBack` (and the constants from the core); `DriveSeated` unchanged.
5. ME1: the seat's serial carries the conversation's number (`8a5b120b`: the count starts again in every conversation, so a later
   conversation's first seat took an earlier one's frame).

The measure: `arm_ik::MeasureSeat` (the drawn head bone against the eyes, the hips against the point under them, the ankles under
the eyes, each leg's shape, in tracking space), in every record's and snapshot's `hands.seat` and the log every 2 s while seated:
`arm IK: seated: Shepard's head bone N m from your eyes; his hips N m from under them, N m below; ankles N and N m below; legs
chair|folded|hanging and ...`. The body follower's mode `first person: seated (the hips on the seat under your head, the legs to
the floor)`.

The tests (`tests/SeatedBodyTests.cpp`, LE1's rig): seat heights 0.30-0.60 m, the player's head upright, leaning 30 cm forward and
8 cm down, 20 cm to the side, 6 cm back, ducked 15 cm, and a standing player (eyes 1.60 m), the body facing 0, 90 and -150 degrees
from the sit (which was turned half round): the head bone within 1.5 cm of the head's pivot and within 0.15 m of the eyes in every
case (0.2-0.9 cm and 12.8-14.6 cm measured), both ankles on the floor, a seated player's hips at the seat's height and within
0.05-0.10 m of the seat (0.25-0.38 m back for the ducked head), a standing player's hips up off the seat (23-53 cm, the legs
straightening). `MEVR_SEATED_BODY_REPORT=1` prints each case.
### 12.4 The seat sets the eye, as in the Mako (2026-11-25)

The owner's run on `87352c52` (Chora's Den, the dancer's seat, standing in the room; snapshot `2026-11-25_23-17-20-526`): Shepard
"still in a strange sitting position", his N7 shoulder plate filling the view. The log every 2 s: `Shepard's head bone 0.14 m from
your eyes; his hips 0.52 m from under them, 0.54 m below` and `turn wanted -171 ... bend 62 deg`. The head bone was where it
should be; the hips were half a metre behind the view and the spine bent 62 degrees to reach it.

Why: section 11's view move (`StepSeat`) takes the view to Shepard's *animated seated head*, scaled to the player. The dancer's-seat
sit leans him forward and down toward the stage, so the view inherited the authored lean, and section 12's body (`PlaceHips`, the
hips on the seat, the spine reaching the head) could only lean as far to meet it. An anchor for the hips under the head (tried
first) changes nothing: from under a head lower than the upright spine reaches, the reach rule slides the hips straight back.

The Mako does it the other way round: the seat sets the eye (the cockpit's eye), the player's head only moves from there. So now:
at the cut down, `arm_ik::SeatUprightHeadComponent()` reads the animated pose's bottom spine joint and puts the head straight above
it at the spine's own length (its bones' lengths summed, head to bottom); the view's move is the old one plus the gap from the
sit's head to that upright head (scaled as the move is; refused past 1.5 m), kept in `gSeatUpright` and taken back at the cut up.
Log `convo: seat: the view at his upright seated head, N m from the sit's (N m flat, N m up)`. `mevr convo seat upright off` is the
broken run (the sit's head, as before). [verify] in the headset: the shoulder out of the view, the hips under the eyes (the
seated line's `hips N m from under them` near 0.1), the bend small.

## 13. The body with the player in the sequels' moments (2026-11-26)

The owner's ME2 prologue: the walk with Joker (`ProNor_Cutscene_Sequence_2`, a moment with his pawn walking 2-4.5 m ahead of the
view) had no body at all, and the renegade grab after the first line left the authored grab on a headless body at the eyes (arm
IK `not on foot` for its 6 s; "a weird black box following my eyesight"). Section 2 B's note: the sequels never slid the body to
the player (`bodyAway` was LE1-only) and hid his pawn by its place (60 units apart).

Now, every game: `game/ArmIk` takes `BodyAway().on` as first person on the sequels too (`OnFoot`, `bodyAway`; ME1's code is the
same), so the body follower's unlimited slide puts the body under the player in every held moment; the sequels' moment hides his
pawn only by ME1's `StepAwayBody` rule on his DRAWN head against the drawn eyes (1 m, 0.2 s; back within 0.6 m, 0.5 s), posing the
hidden mesh each tick (`game/SequelConversationWorld`). ME2's ANIMCUTSCENEs park the pawn at the world's origin while the matinee
animates the bones at the scene, so the rise from the pawn's place counted the floor twice (the first run: the body 120 m under the
player, `hands-off-controllers` 120.30 m): `BodyAwayState::riseFloorZ` (minus the cylinder half height) and
`TorsoGoal::bodyRiseFloorZ` let the writer measure the rise from the pose's own floor when that is more than a metre off.

Checked on the fake headset (stretch `20261126-222325-075-LE2-fpbody`, Save 4, Tali's reintroduction): arm IK drives the whole
moment, the wrists 0.0 from their goals, Shepard's drawn head 0.13-0.17 m from the eyes, `hands-off-controllers` gone (3 findings
left, all seen before: the end's `look-at-body` and `authored-motion`, Jacob `in-a-line`); snapshot `2026-11-26_22-36-16-667-left.png`
shows his arms on the controllers in the cutscene (the same frame was empty before). Not run: a moment whose pawn walks (Joker's
walk; no save at the Normandy), ME3, the headset.

## 14. The power cast off the drawn body (lane BETA10, 2026-11-28; beta blocker B5)

research/86 section 10.2 (the VFX audit, 2026-11-24) saw the cast animations still play in first person: on ME2 the torso (Pull,
Warp, Reave, Singularity) or the right arm (Throw) in front of the eyes 0.3-0.5 s into a cast; on ME3 the right arm off the rifle
and across the lower view (0.2-0.8 s). The owner's rule (2026-11-20): the cast's **logic** stays the game's (when it fires, its
projectile, the cooldown, the squad's reactions, every notify), its **motion** leaves the body the player sees.

### 14.1 What plays the cast (offline: the player's AnimTree)

Read with `tools/conversation-scan <cooked> <new file> --game LEn --class-dump <Class> [--only <package>]` (the skill
`game-data-census`; the dumps are game data, kept in the lane's scratchpad, never committed):

- **ME2.** The player's tree is `SFXGame.pcc`'s `BIOG_AnimTree_Humanoid.BIOG_General_Player_O`. A cast is an **additive**: six
  `SFXGame.BioAnimNodeBlendAdditivePower` nodes named `PowerAdd` (one per posture), children `Primary` (the rest of the pose),
  `AddPower` and `BasePose`. Each `AddPower` is a `SFXGame.BioAnimNodeBlendByPower` (one of them through an `AnimNodeBlendPerBone`
  from `LowerBack`) named `Power-NoCover`, `Power-LowCover`, `Power-HighCover`, `Power-LowCoverLean`, `Power-HighCoverLean` and
  `Power-LowCoverPopup`, children `Idle`, `Casting`, `Release`, `Using` (the enum `EBioAnimNodePower`). Its `Idle` is the same
  sequence node as the additive's `BasePose` (`CB_IdlePose`), so with the weight on `Idle` the additive adds nothing. The power
  (`SFXGame.BioActivePower`: `m_oAnimSet`, `m_bPlayAnimations`, `AnimationReadyForPowerRelease`, `OnAnimCastingBegin/End`,
  `OnAnimReleaseBegin/End`) drives the node natively: `--script grep:BlendByPower` and `grep:m_bPlayAnimations` find nothing in
  SFXGame's script. At the top of the tree: three `BioAnimNodeCameraShake` additives, then the `Custom_FullBody` slot over
  `BioAnimNodeBlendByAction 'Actions'` (its `Biotic(OBSOLETE)` and `Tech(OBSOLETE)` children are unused).
- **ME1.** `BIOG_Male_Player_C.pcc`'s `BIOG_AnimTree_Humanoid.BIOG_Player_O` has one `BioAnimNodeBlendByPower 'Power'`, the same
  four children, as a full blend (its `Idle` is the rest of the tree, a `BioAnimNodeBlendState`).
- **ME3.** The player's tree (`SFXCharacterClass_<Class>.pcc`'s `BIOG_AnimTree_Humanoid.BIOG_Combat_Player_O`) has no power node:
  only BIO_COMMON's old trees do. ME3 casts a power as a custom action (`SFXGame.SFXPowerCustomActionBase`, a `BioCustomAction`
  with a `PlayerCameraMode`, `bDisableLeftHandIK` and body stances), played in the tree's custom slots: `Engine.AnimNodeSlot`
  `Custom_FullBody` (over `BioAnimNodeBlendByAction`), `Custom_Std_Upper`, `Custom_Crouching_Upper`, `Custom_Std_Idle_Lower`,
  `Custom_Std_Cov_Upper`, `Custom_Mid_Cov_Upper`, `Custom_Std_Cov_Lean_Upper`, `Custom_Mid_Cov_Lean_Upper` and
  `Custom_Mid_Cov_Popup_Upper`, children `Source` and `Channel  0..2`.

### 14.2 Why ME2's torso came in front of the eyes: the cast moves the Camera bone

In the game (`mevr animtree active` at the audit's frozen moments, 0.23 s into a Warp): `Power-NoCover` Idle 0.18, Casting 0.33
(`BC_Start` at 0.23 s), Release 0.49 (`BC_End` at 0.11 s); `CameraShake1` 0.30 (`FX_ShotgunSpecial1`). The camera trace (14.4)
shows what the eyes saw: **the additive moves Shepard's `Camera` bone 1.41 m back** (component X 0 to -141 in about 0.3 s of game
time, then back with a 0.39 m overshoot), and ME2's combat camera hangs on that bone (`SFXCameraMode_Combat` HookName `Camera`).
So the view flew 1.4 m back behind him; the body follower slid the body after it as far as its 0.75 m limit, then the anchor went
third person (the view more than 75 units from his animated head) and handed the whole body back to the animation: his back and
torso in front of the eyes, both drawn hands 1.2 m from the controllers at 0.42 s. Throw moved the bone 0.57 m. The mod never
writes `Camera` or `God` (CLAUDE.md), but what the tree composes for them is the game's.

Also: **the base pose was not applied at all.** ME2 builds Shepard's armour at run time (`Transient.SFXCompositeSkeletalMesh_N`:
no saved file), the base is learned only standing still holstered, and the Adept's pistol was drawn the whole run. In every sequel
fight the same holds. And in a test stretch `engine::SettingsFile()` is `Win64\ASI\settings.ini`, so its `body-base` folder starts
empty: no run had ever had a saved base.

### 14.3 What was built (lane BETA10)

1. **The cast's own nodes, covered** (`game/PoseCovers`, a third owner `engine::bone_pose::CoverOwner::Cast`; `kCoverOwners` 3,
   `kMaxCoverBlends` 12): while arm IK drives first person, the cast's nodes compose as if no power played, and every value is put
   back after the compose, so the tree ticks the cast (its notifies, the release, the projectile) as the game wants.
   - ME1 and ME2: each `SFXGame.BioAnimNodeBlendByPower` on the player's tree, `Casting`, `Release` and `Using` onto `Idle`
     (`FindPowerNodes`, one rule by the children's names, the same `FindBlends` as the start steps').
   - ME3: each `Engine.AnimNodeSlot`, every `Channel` onto `Source`, while a power's custom action runs (`BioPawn.CurrentCustomAction`
     non-zero, `BioPawn.GetCurrentCustomAction`'s object an `SFXPowerCustomActionBase`, never a `BioticCharge`: the dash moves the
     pawn through its action) and 0.6 s after it (its blend out). Between casts the slots are published with nothing to move.
   - `mevr pose covers cast on|off|auto` (off: the broken run); the heartbeat's `pose covers: ... cast` counts the covered calls.
2. **A base pose for every mesh** (`game/BodyBase`): a mesh with no base of its own borrows a saved base of the same game whose
   bones fit (`ik::base_pose::Parse`'s 90% rule, files in name order, a mesh built at run time first trying
   `<GAME>-built-at-run-time.pose`): the borrowed rotations over the mesh's own bone offsets (its first capture), until its own is
   learned (learning goes on while borrowed). A mesh built at run time now keeps its learned frame as that file. Log `body base:
   ... borrowing <file>`; `mevr body base borrow on|off` (off: the broken run). With the base on, the grip learns with the gun drawn
   (`body base: the grip for weapon ... learned`) and the cast's additives can't reach the spine, the arms or the hand either way.

### 14.4 The measure (repeatable)

- `game/CameraProbe`: `mevr camera trace` records the shoulders, elbows and wrists too.
- `python tools/skeleton-audit.py --still --arms --cast <trace.csv>`: the cast's window (from 1 s before the audit's first frozen
  moment to 2 s after its last, the pauses found in the trace), each bone's extent against the drawn head (spine 0.5 cm, arms 1 cm),
  each arm segment's turn, and the `Camera` bone against `God` (1 cm).
- `tools/power-vfx-audit.ps1 -Game LE2 -Holder <you> -Powers Throw,Pull,Warp -Moments 0.2,0.4,0.55,0.75,1.1 -TraceS 110 -Tree`:
  a trace per cast (ended before the replay lowers the arm), judged into `audit.md`; `-Tree` dumps `mevr animtree active` at every
  frozen moment. `python tools/vfx-audit-sheet.py <folder> --numbers`: each moment's drawn hands from their grips, the chest in the
  head's frame, the base's state (`numbers.txt`), and the contact sheets.

### 14.5 ME2 on the fake headset

Stretch `%LOCALAPPDATA%\MEVR\sessions\20261128-092950-918-LE2-beta10-me2` (Save 4 made an Adept by
`tools/qa-combos/specs/le2-adept-biotics-audit.json`, a drone 10 m ahead; restored with 0 differences). Before = the build without the
cover (today's main), after = the cover, then the cover and a borrowed base (the HVYb file copied into the stretch's `body-base`, as a
player who learned it on the Normandy has; then `body base: ... borrowing LE2-BIOG_HMM_ARM_HVY_R.HVYb...: 109 bones' rotations`).
Over the cast's window:

| cast | run | Camera bone | chest vs head | right wrist vs head | right upper arm | hands from grips at 0.42 s |
|---|---|---|---|---|---|---|
| Warp | before (`vfx-audit-093214`) | 141 cm | 25.0 cm | 65.1 cm | 54.7 deg | 1.25 / 1.19 m |
| Warp | cover, no base (`094331`) | 2.3 cm | 0.39 cm | 1.3 cm | 0.9 deg | 0.06 / 0.07 m |
| Warp | cover + base (`100049`) | 0.34 cm | 0.00 cm | 0.19 cm | 0.1 deg | 0.06 / 0.07 m |
| Throw | before | 57.0 cm | 10.7 cm | 35.4 cm | 55.2 deg | 0.15 / 0.17 m |
| Throw | cover, no base | 0.34 cm | 0.39 cm | 0.40 cm | 0.4 deg | 0.06 / 0.07 m |
| Throw | cover + base | 0.34 cm | 0.00 cm | 0.20 cm | 0.1 deg | 0.06 / 0.07 m |
| Pull | before | 139 cm | 25.0 cm | 63.8 cm | 54.7 deg | 1.23 / 1.18 m |
| Pull | cover, no base (3 runs) | 0.34-2.3 cm | 0.39 cm (one run 5.9) | 1.2-1.3 cm (one run 22.0, below) | 0.8-1.5 deg | 0.06 / 0.07 m |
| Pull | cover + base | 0.34 cm | 0.01 cm | (22.6 cm, below) | (27 deg) | 0.06 / 0.07 m |

- **The logic is the game's:** Throw's projectile seen 0.30 s after the cast before and 0.26 s after (the bolt's log, research/86
  10.7), moved 0.49 m to the left palm both times (ME2's projectile already leaves from the tracked palm since 10.7); every target
  reacted (`power arc: ... cast straight: its target ... shields 180 -> 0 1.2 s later`); the cover: `cast ... 101 covered, 0 kept
  the call's, 0 rejected` (the tree never ticked inside a compose). The cooldown and the squad's reactions weren't measured (the
  cover only changes weights inside the compose; the power's own state is untouched).
- **Pull's 22.6 cm is not authored:** 1.6-3.0 s after the cast the pulled drone flies past the player and hand contact holds the
  hands off it (`hand contact: ... right hand 2 touch(es) (deepest 14.8 cm, held off up to 18.5 cm ...; 2 by the gun)`, research/73);
  the spine stays to 0.01 cm. It showed in two of four Pulls.
- The residual 2.3 cm of the Camera bone and 1.3 cm of the wrists without a base come from what else the tree composes (the
  `CameraShake1` additive at 0.30, the combat idle's offsets); with the base both are gone.
- Contact sheets (game imagery, in the run folders): before, 0.42 s: Shepard's back in front of the eyes; after: the raised left
  hand with the biotics glow and the pistol in the right hand at every moment.

### 14.6 ME3 on the fake headset

Stretch `%LOCALAPPDATA%\MEVR\sessions\20261128-100827-274-LE3-beta10-me3` (the Firebase Dagger quicksave made an Adept by
`specs/le3-adept-biotics-audit.json`; casts at the floor 7 m ahead: `mevr powerwheel anyplace on`, `-Pitch -12`; the CTHk base
copied into the stretch's `body-base`). Before = `mevr pose covers cast off` and `mevr body base borrow off` (today's main: ME3's
armour is built at run time too, so no base in a fight).

- **The route in the game** (`mevr animtree active` at 0.42 s): `AnimNodeSlot 'Custom_Std_Upper'` (under `AnimNode_MultiBlendPerBone
  'Blend_Std_Upper'`, mask 0) and `AnimNodeSlot 'Custom_Std_Idle_Lower'`: `Channel  1` = 1.00 playing `BC_End`, `Source` 0.00;
  `Custom_FullBody` idle. The cover's log: `the power cast's poses: SFXPowerCustomAction_Throw runs: the custom slots compose
  without it` (Pull, Warp the same), `cast on (auto; 9 found) ... 78 covered, 0 kept the call's, 0 rejected`.
- **What the eyes showed before** (contact sheets): both hands stayed on the controllers (`fromGripM` 0.06 / 0.07 at every moment:
  arm IK has held the wrists since research/86's audit), but **the rifle left the right hand**: upright in the middle of the view
  at 0.23 s, swept horizontally across it at 0.55 s, low at 0.78 s, back in the hand at 1.1 s (the gun's bone `Prop01` is the
  base's Grip group, the animation's while no grip is learned). After: the rifle in the right hand at every moment.
- **ME3's camera doesn't hang on the Camera bone** (0.00 cm in every run).

| cast | run | pelvis vs head | chest vs head | right shoulder | right elbow | wrists | right upper arm |
|---|---|---|---|---|---|---|---|
| Throw | before (`vfx-audit-101015`) | 16.6 cm | 12.8 cm | 15.5 cm | 14.2 cm | 17.4 cm | 13.5 deg |
| Pull | before | 16.6 cm | 12.9 cm | 16.0 cm | 14.3 cm | 17.5 cm | 13.5 deg |
| Warp | before | 16.7 cm | 13.0 cm | 16.0 cm | 14.5 cm | 17.6 cm | 12.7 deg |
| Throw, Warp | cover alone (`102214`) | 0.6-0.7 cm | 0.72 cm | 1.2-1.3 cm | 1.2 cm | 0.9 cm | 2.0-2.1 deg |
| Throw, Pull, Warp | cover + base (`101612`) | 0.00 cm | 0.00 cm | 0.00 cm | 0.06 cm | 0.08-0.09 cm | 0.1 deg |

- **The gun in the hand** (`Prop01` against the right wrist, traced since this lane; Throw, `vfx-audit-102638` before and `102846`
  after): **68.2 cm** before, **0.00 cm** after.
- The cover alone leaves about 1 cm at the cast's first instant (the action seen a tick after its slot starts to blend in).
- **The logic is the game's:** Throw's projectile seen 0.26 s after the cast and gone off at 0.39 s, before and after
  (`SFXProjectile_PowerCustomAction_SuperSeeking`; ME3's projectile has always left from the tracked hand, research/86 10.2).

### 14.7 ME1 (the same rule, its compiled code changed)

ME1's player tree has the same node (`Power`), so the cover applies there too; its base pose was already applied (saved meshes),
which is why research/86's audit saw nothing near the face. Session `%LOCALAPPDATA%\MEVR\sessions\2026-11-28_11-27-54-beta10-me1`
(`tools/fake-headset-session.ps1` with build-mono, the `le1-biotics-audit` combination at UNC20, spawned mercenaries; one freeze at
2.0 s so the release isn't paused; a 16 s trace per cast that also holds the lock's turn to the target, so its numbers are looser
than the sequels'; saves 25 unchanged and 3 restored). `mevr pose covers cast off` then `auto`:

| cast | run | chest vs head | right wrist vs head | the gun in the hand | right upper arm | the release (`BioPawn.ReleasePower`) |
|---|---|---|---|---|---|---|
| Throw | cover off | 2.42 cm | 52.0 cm | 12.8 cm | 66.0 deg | 0.57 s after the cast |
| Throw | cover on | 0.09 cm | 9.3 cm | 0.00 cm | 6.8 deg | 0.60 s |
| Lift | cover off | 0.12 cm | 14.1 cm | 0.00 cm | 9.7 deg | 0.74 s |
| Lift | cover on | 0.02 cm | 6.1 cm | 0.00 cm | 2.8 deg | 0.74 s |

- With the base already applied, ME1's Throw still moved the gun in the hand 12.8 cm and the right arm (its `Power` node is a full
  blend: whatever `Casting` and `Release` do to the gun's bone reaches the drawn pose; why the wrist followed it is [verify]).
- **The release still comes from the animation's notify at the same moment** (0.57/0.60 s, 0.74/0.74 s): the cover changes only what
  the compose takes. The remaining wrist and Camera-bone numbers (6-9 cm, 8 cm in both runs) come from the audit's turn to the
  target inside the trace, not the cast.
