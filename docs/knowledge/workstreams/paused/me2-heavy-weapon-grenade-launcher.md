---
type: Report
title: "ME2 heavy weapon (grenade launcher): muzzle, barrel direction, let-go"
description: "ME2's heavy weapon (the grenade launcher on Lazarus): the muzzle, the barrel's direction, the second hand's grip and letting go to the holster."
tags: [paused-work, weapons, me2, heavy-weapon]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# ME2 heavy weapon (grenade launcher): muzzle, barrel direction, let-go

- Session: ME2 heavy weapon bug report (the owner's report 2026-11-29-193625-LE2); Written: 2026-11-30

## Goal
The owner's reports from Lazarus's server room (LS35-LS37): the grenade launcher "just shooting up from Shepard's chest", "I could
not grip the forward part", then in the headset "angled backwards instead of forwards", the left hand on the wrong place ("a knife
grip"), and "when I ungrip it, it should ... just go into my holster".

## State
All landed on main, nothing uncommitted from this work:
- `f2a12207` ME2 heavy weapons: a muzzle for models without the weapon's socket; projectiles from it.
  - `src/game/Weapon.cpp`: `FallbackMuzzle` (a muzzle-named socket Flash_1/Flash_2/Tracer, else an end of the model's
    reference box on bone 0); `Verify` uses it when `MuzzleSocketName` is missing, logging (not comparing) the native GetMuzzleLoc.
  - `src/game/HandAim.cpp`: `OnFireStartCall`, a CallFunction post-handler on `SFXGame.SFXWeapon.GetPhysicalFireStartLoc`
    returning our muzzle for the player's weapon (projectiles start at the drawn gun).
  - `src/engine/ReflectCheck.cpp`: rows for GetPhysicalFireStartLoc (LE2, LE3).
- `f49612ae` ME2 heavy weapons: the barrel turned the right way round, a let-go puts it away.
  - `src/game/Weapon.cpp`: `BoxMuzzle` (front +X or back -X turned half round Z), `BoxEndCheck` (once in the hand: a box
    barrel more than 90 degrees from the forearm, hand bone's parent to the hand, flips to the back end), remembered per model
    asset for the world (`BoxEndOf` / `RememberBoxEnd`); `Resolved::box` / `boxChecked`.
  - `src/game/Holsters.cpp` (LE2 only): `gHeavyWeapon`, `Carried::heavy`, `StepHeavyLetGo` (a drawn heavy weapon the grip
    held goes back after `[Holsters] releaseGrace` once the grip opens, through `Holster`: TryHolster, in combat
    SetActionState(explore)); called after `StepDeferred` in `Tick`.
  - `src/engine/ReflectCheck.cpp`: LE2 class row `SFXGame.SFXHeavyWeapon`.
- Research: `research/le2-tutorial-gates.md` ("The cause" and "Second pass" paragraphs after the LS35/LS36 table).
  Checklist: `notes/headset-checklist.md` "Lazarus's later tutorials" (the grenade launcher line).
- Installed: yes, all three games run 0.5.0+913f6d024e (has f49612ae), installed 2026-11-30 by another session's play-latest.

## Verified
- build-trilogy (MEVR-LE1/2/3-mod) and build-mono (MEVR-LE1, MEVR-LE2, tests) build; ctest 96/96 after each commit.
- f2a12207 in the owner's headset (2026-11-29 20:12, LE2.log and snapshot 2026-11-29_20-12-18-049): the launcher verified
  ("its muzzle is the front of its model's box at (59.6, -0.1, 12.3)"), held, the support grip taken; but the barrel was
  reversed (grip barrel in the hand's axes (-0.234, 0.953, 0.193) vs the pistol's (-0.04, -0.997, 0.07); LHIK -14.9 along it).
- Offline facts (conversation-scan `--class-dump SkeletalMeshSocket` over every ME2 package): HVYa (`WPN_HVY_MDL`) has no
  sockets; HVYb only Flash_1/Ammo; HVYc-HVYf Flash_1/Flash_2/Tracer along +X of Root. `--script grep:MuzzleLoc` gave
  SFXWeapon.GetMuzzleLoc's fallback (the right hand socket + FireOffset) and GetProjectileFirePosition.

## Not verified / known problems
- f49612ae not seen in the game: the flip (`weapon: ...: the box's front points N degrees from the forearm`), the left hand on
  the front handle (expected: the LHIK spot is now +14.9 along the barrel), grenades leaving the barrel
  (`hand aim: projectile start at the muzzle ...`). The let-go was seen by the owner on 2026-12-03: it put the launcher away
  and the wheel equipped it again (ME2 keeps it; ME3's keep-in-hand rule is not needed on ME2).
- The box end is an estimate of the barrel's end (the box can be loose); the grenade may spawn a little off the real muzzle.
- The flip test assumes the hand bone's parent lies along the forearm and the wrist is not bent past 90 degrees at the first
  held tick; skipped while the gun is in the left hand (`gunInLeft`).
- A heavy weapon has no sight profile and the support-grip log calls it "sniper rifle"/"no ranged weapon" (labels only).
- The let-go logs the weapon as "none" (`slots::Name(Weapon::None)`); `gPending` carries Weapon::None.
- Not touched: ME3's heavy weapons (they keep their own rule: switchLosesHeld, le3PutAway).

## To resume
1. Read `research/le2-tutorial-gates.md` "The cause" + "Second pass", then `src/game/Weapon.cpp` (`FallbackMuzzle`,
   `BoxMuzzle`, `BoxEndCheck`, `Verify`) and `src/game/Holsters.cpp` `StepHeavyLetGo`.
2. Unattended check (skill `sequel-run`): prep/launch, `load.ps1 -Fixture lazarus-35` (tools/scene-reach-arrivals.json), walk to
   the POI `SFXPointOfInterest_3` (2552, -33402, 940), head pitched -35 degrees, A (gives the launcher); the game's weapon
   wheel: left trigger held, left stick at 225 degrees, A (equips it, LS36). Replay a held right grip, then let go.
3. Judge `LE2MEVR.log`: the `weapon:` box lines (front then back), `hand aim: projectile start`, `support grip: candidates`
   (LHIK positive along the barrel), and `holsters: heavy weapon let go`; fire once (RT) at LS37's mechs and snapshot.
4. If the box end is visibly off the barrel, add a per-model muzzle offset instead of the box (or log the mesh's bones at
   Verify to find a barrel-end bone).
5. On success: tick the checklist line, drop [verify] in the research note, update docs/trilogy-plan.md T22 if it moves.

## Waiting on the owner
- Headset check of 0.5.0+913f6d024e at LS36-LS37: does the launcher point forward, do grenades leave its barrel, does the left
  hand take the front handle, does letting go put it away? (yes / which one is still wrong, with a snapshot)
- ~~Is the let-go's put-away what you want, or a back slot?~~ **Answered 2026-12-03** (the owner: "Heavy weapon equip should
  now be both left and right hands to the back and both have to do a grip, current weapon wheel is not ideal"): built as the
  two-handed back grab (`body_slots::BackGrab`, `[Holsters] heavyBackGrab`, docs/systems/weapons.md "Body holsters"), ME2 and
  ME3; the let-go put-away stays. The same day: a triple buzz on both hands as they reach the back, and ME2's heavy weapon tips
  (LS36's, the wheel tutorial's) rewritten to say the back grab (`game/TutorialHints`). Unchecked in a game.
