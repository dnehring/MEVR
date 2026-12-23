# 136. ME3's Reaper on Rannoch: the targeting laser in VR

2026-12-23. The owner: "there's a level where we're attacking a reaper with the laser marker to signal the fleet. We need to make
sure that works (and probably make it a little easier for VR for difficulty)". The end of Priority: Rannoch, `BioP_Gth002`,
`BioD_Gth002_310OnFoot`; the same weapon is used once before, on the tower (`BioD_Gth002_210Tower`). Read from the installed game's
own script and level data with `tools/conversation-scan` (`--script`, the skill game-data-census), then played on the fake headset.
Units are the game's (100 = 1 m).

## 1. How the fight works

- **The weapon** is `SFXGameContent.SFXWeapon_Heavy_Geth02LaserTarget` (an `SFXWeapon`, game mode 0: on foot). The script
  (`Seq_BossFight_Initialization`) puts it in Shepard's hand and gives it a `PaintLocation`, the `TargetPoint_12` actor: **the mark**.
- **While the trigger is held** (`bBeamEnabled`) the weapon's `Tick` traces 300 m from the middle of the game's camera and moves the
  mark, and the drawn beam's end (`BeamEndLocation`, `DotLocation` on its `LaserComponent`), to what it hits. The gun's own
  direction plays no part. A shot on letting go moves the mark once more, to the shot's hit.
- **The lock** (`Seq_Lazer_Targeting_Handler`): 3.1 s of held trigger with Shepard still, played five times slower while Shepard's
  speed is over 0.6 units a second. Letting go runs it back. Locked: `LockActive`. The lock does not ask what is being pointed at.
- **The hit**: ten times a second, while the weak spot is open and the lock holds, the round ends when the mark is within
  `CoreRangeCheck` = 1200 (12 m) of the core (`Emitter_38`, the source of the Reaper's beam).
- **The rounds**: tutorial, two sections, the last, then the conclusion (slow motion, a faster lock; no hit by its end kills).
- **The Reaper's beam** (`SFXSeqAct_ReaperFireTrace`) starts 40 m in front of Shepard (35 m in the last round), goes from 3 to 12 m/s
  and turns after where Shepard will be; touching it is death, whatever the health. **Difficulty is its turn rate** in degrees a
  second, the last round's after the slash: Narrative and Casual 2/2, Normal 7/5, Hardcore 9/7, Insanity 10/8.
- **When the beams come** (measured in the game): the first about 10 to 12 s after a hit, then **one about every 6 s, 4 to 4.5 s
  each, for as long as the next hit takes**; they never stop by themselves. A beam reaches a Shepard who stands still in 3.5 to
  5 s; a full sidestep is 3.4 m/s. So the 3.1 s lock has to be made between two dodges.
- `PlayerMoving` is true while Shepard stands **still** (the log's and `mevr laser status`'s `still`).

## 2. What failed in VR

- **Neither the hand nor the head could aim it.** The mark comes from the middle of the game's view, which VR keeps level: it ran
  dead level from the camera, whatever the gun pointed at.
- **It could be lost.** ME3's heavy weapon as loot (docs/systems/weapons.md) drops one when the grip opens away from the back. The
  game marks this one as never tossed (`bTossOnWeaponSwitch` false) and the mission can't go on without it.

## 3. The fix and the easing (`game/TargetLaser`)

- The mark after the weapon's `Tick` is the same trace along the held gun's line (`hand_aim::GunLine`). `Tick` has two callers, the
  engine and the firing state's own script, so the handler sits on both `ProcessEvent` and the script-call hook; with the first
  alone nothing moved while firing.
- `target_laser::Is` keeps it in the hand (`game/HeavyLoot`, `game/Holsters`).
- Easier, both numbers the level's own script variables: `CoreRangeCheck` times 1.5, and the beam's `TurnLimit` times 0.7. The
  engine copies the linked variable into the action before each update, so writing the action's own field does nothing: the linked
  `SeqVar_Float` is what is eased, and put back.

## 4. Checked in the game (fake headset, replayed hands, 2026-12-23)

`tools/le2-halcyon-run/reaper-laser.ps1` on the mission save `BioP_Gth002` 12 (Narrative), one stretch:

- **Aim: pass**, three times: the hand 10 degrees right and 8 up moved the mark 10.1 to 10.4 and 7.9; the head alone 0.6 at most.
- **Let go: pass**: three bursts with the grip closed, open and closed again at the hip; the laser never left the hand.
- **The fight, easier on: won** once from start to end, about 85 s after the first shot: tutorial, both sections, the last round, the
  conclusion, then the fleet's bombardment on the cinema screen; five beams dodged by sidesteps. The script counts four hits: the
  conclusion's starts the scene (game mode 10) before the count. Earlier runs died by the script's own faults: idle in the
  conclusion after four hits, held up by a snapshot while a beam came after one.
- **How far the mark lands from the core** when aimed straight at it (it lies on the hull, the core behind it): 8 to 17.6 m in the
  won run, so 18 m took every sample and the game's 12 m between none and three quarters of them, by round. This is why `coreScale` stays 1.5.
- **Easier off: no verdict.** The one run died in the tutorial with the mark 15 to 22 m off, but the script aims again whenever
  the mark is past 0.8 of the radius and lets go of the trigger to do it, so it never held the 3.1 s lock. A person might win it.
- **The drawn beam is right**: a thin red line from the muzzle to the reticle. The thick red beam ending on the Reaper is the
  level's own: it is there with the trigger released and the gun pointed elsewhere (an hour went into "fixing" it). With
  `mevr laser aim off` the thin one leaves the muzzle level, toward the middle of the game's view.

Not checked: any difficulty above Narrative, the tower's use of the laser (`BioD_Gth002_210Tower`), a person in the headset.
