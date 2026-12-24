<!-- SPDX-License-Identifier: MIT -->
# 135. ME3 mission saves: a save at every checkpoint, to replay and audit any level

The owner, 2026-12-21: ME1's generated saves "along the whole area" were immensely helpful; build the same for ME3, to audit its
levels quickly, and test the Atlas and the mounted guns with it. This is ME3's counterpart of ME1's validation saves
(`tools/conversation-sweep.py saves`, research/69), for whole missions instead of conversations.

**State (2026-12-21): working in the game** on the fake headset; section 6 has the loads, section 4 the Atlas and the gun. Both
kinds of checkpoint resume their fight: with a saved bool (GthN7a 12) and by the plot alone (Cat004 13: the hangar's troopers,
Guardian and two Atlases came). The Atlas had three faults a player meets (no aim up or
down, the crosshair 9.4 degrees low, no rocket from a controller): closed 2026-12-23, its arms on the player's hands.

## 1. How to use it

```powershell
python tools/mission-saves.py scanner                                # once: builds the scanner (the shared one can be too old)
python tools/mission-saves.py scan BioP_Cat004                       # once per mission: its script, from the installed game
python tools/mission-saves.py list BioP_Cat004                       # its checkpoints, in order, and what is doubtful about each
python tools/mission-saves.py write BioP_Cat004 BioP_GthN7a --base <save.pcsav>      # a save at every checkpoint with a place
python tools/mission-saves.py write BioP_OmgJck --base <save.pcsav> --package BioD_OmgJck_600DockBay --place=-6950,-26898,-494,0
python tools/mission-saves.py places                                 # every mounted gun and player Atlas in the scanned missions
tools\le2-halcyon-run\mission-saves.ps1 -Holder <you> -Map BioP_Cat004 [-Only 3,14]   # in an open ME3 stretch: load and judge each
python tools/mission-saves.py dictionary                             # every save, what it is for, how its last load went
```

- `--base` is any save of the career and class to play as; it is only read. It must have a weapon loadout. The new saves keep its
  class, powers, weapons, difficulty and the story outside the mission.
- Outputs are game data and stay local: `%LOCALAPPDATA%\MEVR\scene-data\le3\missions` (`<map>.jsonl`, `plot-events.jsonl`,
  `saves\<map>\NN-<name>-<sha8>.pcsav` with `manifest.json` and `results.jsonl`).
- Start Python once for many missions (`write` takes a list): its start costs more than a mission does.

## 2. What a checkpoint is in ME3

Read with `conversation-scan --mission-graph <BioP>` (`tools/conversation-scan/MissionGraph.cs`): every package the mission
streams, its Kismet with links, variables and the few actors the script points at. The packages it follows are the navigation
graph's (`NavGraph.Streamed`); its output for BioP_ProEar is byte for byte what it was before that code was shared.

- Every autosave is a `SFXSeqAct_SaveGame` (or `ForcedSaveGame`), usually inside the shared sequence `REF_Auto_Save`, with a
  `SFXSeqVar_SavedBool` linked to it. The sequence sets the bool, saves, clears it. At a load, `SFXSeqEvt_LevelIsLive` asks "Was
  this save just loaded?" and with the bool still set fires "Save Loaded", which starts the encounter from there.
- **A save's `kismet_records` guid is that variable's `MyGuid`**, its four little-endian ints read as one Windows GUID. Confirmed
  offline: an autosave of the owner's on BioP_ProEar carries the guid of a SavedBool in BioD_ProEar_400.
- Other checkpoints have no saved bool and resume by the plot: `LevelIsLive` leads to `BioSeqAct_PMCheckState` (the hangar of
  BioP_Cat004 asks which waves are done). A save for one is right only if its plot is.
- At a load the persistent level's `REF_PlaceOnceInPersistent_ME3` rebuilds the squad from the plot: 17663 Liara, 17664 Kaidan,
  17665 Ashley, 17666 Garrus, 17667 EDI, 17668 the Prothean, 17692 the Marine, 17836 Tali. 17677 must be set ("henchmen
  handled"), 17807 (a chapter save) and 18821 (squad chosen in the level before) clear.

## 3. What the tool works out for each save

| Part of the save | Rule |
|---|---|
| place | the nearest teleport of the player or touched volume on the way to the save, moved to the nearest floor node (`scene-reach`'s navigation data); without one, the middle of the package's floor |
| plot | every bool the mission's own transitions set is cleared, then the transitions before the checkpoint are replayed in order: the earlier parts' by the mission's own package numbers, then its own chain |
| streaming | the named states switched before it; if its own package still doesn't show there, the state that shows it, unless the package's own script had switched itself off before the save (`handed` in the manifest: CerJcb 2 saves after the landing fight, with `state_AssaultDone` on; 12 of the 446 saves) |
| levels | what the `BioTriggerStream` volumes round the place show and load in those states |
| the encounter | its saved bool in `kismet_records` |
| Shepard | the class's combat pawn, not injured, the loadout's weapons carried (a save from a hub lists none) |
| squad | `--squad liara,garrus` by default |

"The mission's own" means the package's second name part is the map's (`BioD_Cat004_*` for `BioP_Cat004`): what other levels lend
and the squad's levels must not rewind the career.

Over the 42 single-player maps scanned: 558 checkpoints, 452 with a place; 121 with a saved bool, 67 of them with nothing doubtful.
The doubts are in the manifest and `list`: no event with a place (163), no place at all (106), a package that doesn't show (20).
`--place x,y,z[,yaw]` settles a bad one by hand.

## 4. The Atlas and the mounted guns

| What | Where | Note |
|---|---|---|
| The player's Atlas, Grissom Academy | `BioD_OmgJck_600DockBay`, spawned at [-6625, -26898, -494] | an AI factory makes it when the level goes live and plot 21208 (the dock bay fight) is clear: the package's own start is enough (`BioP_OmgJck` 1600) |
| Atlases of Cerberus HQ's hangar | `BioD_Cat004_125HangarBay` | wave 1's lower closet, wave 4's left and right: made during the fight |
| Leviathan's surface and diving mechs | `BioD_Lev004_100Surface`, `_200Underwater` | placed as other classes; not in `places` yet |
| Fixed guns | Cat002 100Intro, CerJcb 400Roof, End001 450Barricade, GthN7a 310Turret (two), KroGar 550Barricade | End001's can't be left (`bAllowedToLeave = false`) |
| Guns on a moving base | GthN7a 450Shuttle2, Gth002 300Chase | |

`tools/le2-halcyon-run/atlas-use.ps1` plays the Atlas as a player does (A, look, walk, strafe, turn, fire, left trigger, melee, Y,
out) and judges it by game mode, pawn and where it walked. The guns have `mounted-gun-use.ps1` since research/le3-mounted-guns.md
section 14; a generated save beside a gun replaces its ten minutes of opening the map.

### The Atlas in the game (2026-12-21, Grissom's dock bay, fake headset)

`atlas-use.ps1` runs near, v2, c and pitch. What works:

- A at 1.9 m from its centre boards it (at 2.9 m nothing happens); Y gets out, and Shepard has his hands back.
- The view is **first person in the cockpit** (the cracked canopy, the frame, the side monitors), not third person as the code
  reading said. The head looks round in it. No arms are drawn. The HUD (Exit Y, LT, RT, Melee B) is on the panel.
- The left stick walks it, the right stick turns it, RT fires, B is its melee. It was never thrown out. About 118 fps.

What doesn't:

1. **It can't aim up or down.** Two seconds of full right stick up left `ControlRotation`'s pitch at -29 units (-0.16 degrees).
   The MEVR baseline pins `DecoupledPitch` (`src/halcyon/le3/me2_menu.cpp`, `ApplyStickDecouple` zeroes `sThumbRY`) and turns
   head aim off, because on foot the hand aims. In the Atlas nothing aims in their place, so every shot goes out level.
2. **The crosshair is 9.4 degrees below the shots.** The game's own (`SFXGUI_CrosshairReticle`, small and blue, alpha 100, not
   suppressed) is drawn on the body-locked HUD panel, 0.25 m below the eyes at 1.5 m: 1292 against 1108 of the eye's 2216 pixels
   at 90 degrees. The scorch is at the view's centre (atlas-v2's fire and lt snapshots).
3. **The rocket never fired from a controller** (found 2026-12-23; that scorch, taken for the rocket's, must have been the
   cannon's): the left trigger is LB on foot, the Atlas has the rocket on LT.

All three are closed since 2026-12-23 with the arms below: the right hand's ray aims, the shots and the rocket follow it, the
ring is on it, and the left trigger is LT while piloting.

Boarding once needed a second A at about 37 fps (atlas-near, cause unknown), and six presses failed while the game drew 2-3
frames in 10 s (section 6). At normal speed the first A boarded it in each of the three full runs since (v2, c, pitch).

**Its arms on the player's hands** (the owner, 2026-12-22: as in Titanfall 2; built and seen in the game
2026-12-23, below). Read offline from
`SFXPawn_Atlas.pcc`, `CRB_ATA_NKDa_MDL` (50 bones; rest places in units, forward, right, up):

- Left: `leftArmClav`, `LeftShoulder` (-5, -101, 272), `LeftArm` (-37, -102, 214), `LeftHand` (14, -111, 152), two two-bone claws
  (`LeftClaw01/02`, `RightClaw01/02`, all on this hand), `Socket_Claw`. Shoulder to hand about 148.
- Right: `rightArmClav`, `RightShoulder` (-5, 101, 272), `RightArm` (-37, 101, 214), `rightCannon` / `RightHand`, `Socket_cannon`:
  the muzzle. Shoulder to `RightHand` about 187.
- So each arm is the clavicle, upper arm, forearm and hand that `engine/BonePose` and `core/ik/ArmPose` solve. The player's
  `ViewPitchMin/Max` is 22.5 degrees each way; `AtlasMelee`, `AtlasHeavyMelee` and `AtlasSyncMelee` are its melee actions.
- At rest the arms hang below the canopy; raised with the hands they are in view.

**Built** (`game/AtlasArms`, `core/ik/MechArms`; how it works: [docs/systems/mako.md](../docs/systems/mako.md) "ME3's Atlas"). On
the fake headset in the dock bay, 2026-12-22 and 23 (sessions `*-LE3-atlasarms`, `atlas-arms.ps1`):

| Check | Result |
|---|---|
| Aim | hand 35 degrees right, 30 left, 30 up, 25 down: the barrel points at what the ray hits each time; the ring on it |
| Shots | 12 of 12 to the hand's point (game yaw 3168, sent 5883; pitch 0, sent 1537), the scorch under the ring at 13.9 m |
| Arms | none seen with a `ParentAnimComponent` (the engine draws the parent's bones); without it both, lit and textured |
| Place | from the shoulders (first mapping) the claw stood 49 degrees left for a hand 26 left; from the seat, times 2.2, in line with it |
| Claw | the left grip closes it |
| Swing | a 4.1 m/s stroke over 0.20 m: one smash, the view steady; the same way at 0.45 m/s: none |
| Looking down | arms hanging at the sides stay outside the cockpit, nothing through it |
| Rocket | never fired from a controller (LT went out as LB; no `TightAim` in the call trace); now `TightAim`, the projectile, its scorch by the ring 20 degrees left and 12 up |
| Out and in again | Y puts Shepard back in his own body; aboard again the arms and the swing work; no crash |
| Frame rate | about 105 to 117 frames a second with the arms drawn (the fake headset, 1050 to 1172 frames per 10 s) |
| Not checked | a fight, the hangar's Atlases, a headset |

The machine's eyes are at (45, 7, 316) of its component space, its shoulders at (28, -100, 272) and (9, 98, 270).

### The mounted gun on this build

Rannoch's tower gun from GthN7a 12, `mounted-gun-use.ps1` (it now fires while both hands hold the grips): refused from 3 m,
manned with A from within 0.9 m with the eyes not moved, both grips taken, 58 shots with the right trigger while held, both hands
let go shut it down and Shepard is on foot (the log's grab, trigger and let-go lines).

That save puts Garrus and Liara inside the gun: he hides the handles, and the first shots hit them 0.5-0.8 m out. Write a gun's
save with `--squad ""`. Repeated so (missions3, gun-use-g): in the pictures both hands are closed on the gun's two handles, held
level and swung 23.6 degrees while firing, the shots land where the barrel points (5.0 m out), and the let-go puts Shepard back on
foot. When a view frame is late the log shows both hands letting go and closing again within about 0.01 s, still 99-100% on the
handle.

## 5. Checks

- `tests/MissionSavesTests.py` (ctest `mevr-mission-saves`): an invented mission through checkpoints, places, plot, streaming, the
  written save and the verdicts; the base save's bytes are unchanged.
- `conversation-scan --self-test`; the navigation graph of BioP_ProEar compared before and after.
- In the game: `mission-saves.ps1` gives each load a verdict: `ok`, `off` (what is wrong), `wrong world`, `no load`, `no answer`.

## 6. The loads (2026-12-21, fake headset)

446 saves in 32 missions are written; 39 were judged, at least one in each of the 32 (about 40 s each):

| The generator's doubt | ok | not |
|---|---|---|
| none, or only about the place or the saved bool | 26 | 2 (End001 14, End002 5) |
| "... turned on to show its package" | 4 | 5 |
| "its package does not show there" | 0 | 2 |

**So trust a save without the last two doubts, except in the final mission (below), and expect one with them to be wrong:** 93
of the 446 have one. What the wrong
ones do: the level's own script goes back to the state its plot says (KroN7a 5, KroGar 10, Lev002 5, SPRctr 1: Shepard at the
place, the part not shown), sends him elsewhere (End002 7), opens squad selection (End001 25), or drops him through the floor
into "Critical Mission Failure" (Gth002 2). GthN7a 14 and Cat004's hangar are among the four that work.

**The final mission doesn't resume.** End001 14 and 25 both open squad selection (game mode 9); End002 5 and 7 both start at the
opening (60540, -659, 22801), Shepard injured (mode 6). It is the mission, not the checkpoint, so none of End001's 24 and
End002's 11 saves is to be trusted. Where to look: `BioD_End002`'s `Main_Sequence.SFXSeqEvt_LevelIsLive_0` chooses the part;
what opens End001's squad selection isn't found. SPRctr (one save, flagged) is the only other mission with no good load.

**London by the mission's own test jumps (2026-12-24): the places draw, no fight reached.** `me3-jumps.ps1 -Start open:BioP_End001`
confirms the squad and stands in the opening scene; `ce ruins1` (the parking garage) and `ce ruins8` (the harvester fight) put
Shepard and the streaming there, but the game stays in the opening's cutscene or movie mode, so nothing can be played. Four tries:

1. Watched only: game mode 10 (cutscene) throughout.
2. The opening's scenes and cutscene switches ended before the jump: game mode 0 for about 11 s, then the level began its opening again.
3. The jump, then the first loaded `BioSeqAct_BioToggleCinematicMode`'s input 1 (off): still mode 10.
4. The same with every loaded switch, but this jump landed while the opening's movie played: mode 8 for the 100 s watched, and the
   switches, fired only in mode 10, never ran.

Next, if someone takes it up: wait for the movie to end (mode 10 again), jump, then fire every switch (`-EndCutscene`). Untried in
that order. Playing the opening through by hand avoids all of it.

Omg004 15 was still loading when the run's time cap closed the game: no verdict. The last eight loads ran on a busy machine (5-50
frames a second), so they say nothing about speed.

**The slow stretch.** In the first run the game fell from about 100 frames a second to 2-3 in 10 s after 11 loads. The second run
did 23 loads in one launch without it (110-140 in most places, 34 in Omg003 and 37 in Cat003, not looked into), so it isn't the
number of loads. At the time three Unreal Editor processes and a light
build of another project took about 20 cores; that is the likely cause, not a proven one. Look at the frame rate before judging a
check: a 0.25 s press is lost at that speed.

## 7. Next

1. The Atlas arms in the headset (notes/headset-checklist.md).
2. The final mission (section 6): what its start asks of the plot.
3. The "turned on" class: read what each level's `LevelIsLive` asks of the plot, and set that instead of the streaming state.
4. The guns of section 4 not yet manned from a save, and Leviathan's two mechs.
5. ME2: the checkpoints are found, the saves are not written yet (what is missing: the skill `mission-saves`, section 5).
