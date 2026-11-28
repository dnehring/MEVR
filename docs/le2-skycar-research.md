<!-- SPDX-License-Identifier: MIT -->
# LE2 Skycar chase research

The first-person cockpit runs during the Lair of the Shadow Broker taxi chase. The mission still possesses `SFXVehicleHover_TaxiCab`. The replacement cabin follows the native chassis, and the driver camera and orange electronics are enabled by `[Experimental] SkycarFirstPerson=1` with the fitted taxi and `SkycarCockpit.sky` installed locally.

## Driving controls

| Control | Current behavior | Verification |
| --- | --- | --- |
| Holographic steering grips | Squeeze near either side and turn the held grip around the hub. Both hands can contribute. Full lock is 90° from center in either direction. The center hub stays fixed. | The offline controller test held both grips through a full left-to-right and right-to-left sweep. The hand targets matched the rotating grip positions and their orientation changed continuously. Physical headset reach and steering through the chase remain unverified. |
| Shepard’s hands | The Skycar supplies its seat and moving grip targets to Mako V1’s seated VRIK. A squeeze near either grip blends the corresponding wrist onto the handle with the thumb up and curls the fingers around it. Released hands follow their controllers in the Skycar’s first-person view. | In the native chase replay the parked Shepard mesh updated continuously, both hands took and released their grips, and the measured held palms landed within 3 cm of their anchors. Physical-headset comfort and fit across different armor remain open. |
| Right trigger and left trigger | The generic vehicle bridge forwards the native trigger pair. It has no Skycar-specific accelerator or brake binding. | The taxi’s update uses the controller’s boost flag, its thrust reserve, and a forward force. The regular propulsion and braking paths still need to be traced in a live drive before mapping separate accelerator and brake inputs. |

`SkycarControls` converts a held controller’s radial movement into the game’s left-stick steering axis. It feeds the same normalized steering value back to the holographic grips. Releasing both grips hands steering back to the normal input. Recenter, a vehicle replacement, loss of tracking, and leaving the driving mode clear the grab state.

The exported grip geometry cleared the v014 cockpit and fixed hub at every one-degree sample from −90° to +90°. Each palm anchor moves about 30 cm from neutral to full lock. Reach and clearance for Shepard’s forearms still need a live check.

The desktop mirror uses the finished VR eye while the fitted taxi is driven. The Direct3D test rendered the wheel at full right lock and measured an exact RGB match between the eye and its desktop mirror at 1280×720 and at 1600×720 with side bars. The corrected mirror still needs a live chase check. EA's launcher timed out before Mass Effect 2 started on the follow-up launches.

## Driver hand fit and trigger layout

- Each grip supplies a palm anchor and handle tangent at the angle used to render the hologram. The thumb points up at neutral and rotates with the grip. The shared solver uses the equipped Shepard mesh’s knuckle position and palm normal to seat the fist. The index finger starts at a half curl and can close farther with the trigger. Check wrist alignment and finger clearance at neutral and full lock against the grip’s actual thickness.
- Use the fitted cockpit cushion and footwell to place the pelvis, knees and feet. The parked Shepard pawn retains its equipped body. First-person placement hides its skinned attachments and restores its placement and visibility when the taxi, tracking or first-person view goes away.
- Map physical RT to acceleration and physical LT to braking while the local player drives the fitted taxi. Measure the native forward input, speed cap, and boost reserve in the chase. Establish whether the taxi has a native brake input and whether releasing it preserves the scripted pursuit speed and recovery behavior. Keep the brake active when both triggers are held.
- Check each hand alone, both hands together, hand-off during a turn, and release and re-grab. Verify that a seated player can reach both grips at neutral and full lock. Use native vehicle speed and chassis direction to verify that the triggers accelerate and slow the taxi while the hands remain latched. Repeat at a checkpoint reset and through chase exit, recenter, and menu changes.

## Passengers and original cues

- Liara sits beside Shepard. The chase’s active conversation takes precedence over her menu-tap loop. The simulated-headset test exercised a stock line ending normally and a second line being interrupted. The test confirmed the return to the background loop in both cases.
- The rear passenger uses the selected squadmate’s appearance and the stock right-rear seated pose. Garrus and Tali were checked in the chase fixture.
- Lip-sync research found both original FaceFX variants in each of the five localized chase packages. The live conversation exposed the expected facial track name. The cabin double lacked a working native FaceFX instance, and the packages with baked skeletal face clips still failed during chase loading after a clip-parenting fix. The locally installed chase files were restored and verified by hash. Visible lip sync remains open.

The host source and authored seat scripts are tracked for the prototype. Cooked game packages, the cockpit payload and test captures are local artifacts. There is no Skycar deployment in the public installer.

### Liara's spoken lines and passenger animation (2026-11-27)

Liara has original, line-specific facial animation for **all 29 of her entries** in the playable chase conversation, `twrli2_liaracar_a_dlg`. A read-only inspection matched each owner entry's subtitle ID to its VO timeline, Wwise play event and both `FXA_<ID>_F` and `FXA_<ID>_M` in the owner FaceFX sets. All 58 tracks per locale contain keys with changing facial weights. The same coverage was present in INT, DEU, FRA, ITA and POL in both the expansion and patch package copies. Select the variant reported by the active conversation. Legendary Explorer documents the dialogue string reference and exposes audio and facial animation separately. [Dialogue Editor overview](https://github.com/ME3Tweaks/LegendaryExplorer/wiki/Overview-of-the-Dialogue-Editor)

| English cue | Subtitle ID | Original F-variant facial data |
| --- | --- | --- |
| “There she is!” | 371315 | 116 keys, 26 changing channels. The jaw and upper lip move, with a blink and brow accent. |
| “She's dropping proximity charges!” | 362491 | 306 keys, 31 changing channels. These include lip rounding, puckering, tongue movement and head emphasis. |
| “Truck!” | 375058 | 24 keys, 8 changing channels. The last key is at 0.328 s, so a long facial fade would swallow much of the warning. |

The 44 dialogue timeline groups in the English chase package each contain a single VO track. The other four locales have the same track layout. These timelines supply no separate arm or torso gesture for each warning. Some FaceFX lines do carry authored head or neck emphasis. The mission gives its crash cinematic a separate Matinee and an explicit Liara pawn binding.

**Why the cabin face is quiet.** The chase conversation's Owner link (#2884 → #2886 in the inspected chase) looks up `hench_liara`. Its saved object reference is a point of interest (#22040). The mission's actual `SFXPawn_Liara_0` (#22019) also carries that tag and the crash sequence references it directly. The resolved speaker during a live line still needs to be recorded. Our visible passenger is a third actor, a skeletal mesh actor whose head follows its body's pose. In the recorded native-rig test the conversation supplied a matching FaceFX name and both sets loaded, but neither component reported facial playback and the explicit play call did not report success. Small idle jaw fluctuations also occurred after the line ended. The original Liara pawn also has a parented head, so that feature alone does not explain the failure.

**Recommended first prototype.** Instrument one short warning and one longer line. Record the resolved conversation owner, visible actor, body/head components, active FaceFX name and VO timing together. First prove that a dialogue-capable Liara pawn can play the stock face on the visible seat occupant with the original audio firing once. If the native pawn owns the line, test seating and restoring that pawn for the playable section. If the point of interest owns it, test an explicit Owner binding scoped to this chase conversation. Preserve the point of interest for its other mission uses and release the passenger before the crash cinematic takes control. Verify attachment, retry and the cinematic handoff before extending the fixture.

**Transition behavior.** Keep the seated animation running beneath speech. A normal warning starts its facial performance on the VO cue and leaves Liara free to continue a menu tap. If an authored body gesture requests her arms or head, blend that part of the seated pose into the gesture and return to a compatible idle phase before scheduling another tap. Give an interrupting line immediate ownership of the face and release the previous one even when the conversation object stays the same. On silence, release the facial layer. Today's observer blends the whole body to a held seated pose over 0.18 s and restarts the tap loop from frame zero on its 0.26 s return. The previous normal-end and interruption tests verified that switch. They did not demonstrate facial playback or a smooth mid-reach handoff.

**In-game acceptance.** From the driver's seat, capture audio and Liara's face together for a short bark, a longer cue, an interruption mid-word and a cue beginning halfway through a reach. Check for distinct mouth closures and releases on the heard words, one audible voice, continuous hand movement and a quiet mouth between lines. Repeat through checkpoint retry, a second voice locale and the transition into the crash. The asset audit ran offline. Visible synchronization in the taxi remains unverified.

### Native lip-sync prototype and repeatable chase test

The live chase resolves both Owner and speaker to `SFXPointOfInterest_5` during Liara's warning. The installed stand-in rejected direct playback of the stock FaceFX set. Temporarily binding the chase's Owner pin to the original Liara pawn made the stock conversation play the original FaceFX track on that pawn. The prototype transfers the resulting local jaw, lip and other facial bone transforms into the seated stand-in's current pose. The seated loop supplies the arms and body continuously. Speech blends in over 45 ms and the face releases over 100 ms when the native track ends. An interrupt can replace it immediately with another native line. The crash still has its own binding to the original pawn.

The protected run opened the Lair once. The gameplay DLL hot-reloaded while the taxi was already active. Repeating the proximity-charge cue recorded changing facial transforms on the seated component as the tap time advanced with zero weight on the held cue pose. The scripted interruption advanced from `FXA_362491_M` to `FXA_362492_M`. Cue reports cover the native playback state, the current speaker, the number of seated face-pose writes and the live tap phase. The run did not record synchronized video and sound, so the expression on screen and the voice's perceived location still need a driver-seat check.

The prototype is opt-in with `SkycarLiaraLipSync=1` in the effective `[Experimental]` settings. In a protected LE2 session with the development DLL loaded, the following replays a warning using the current vehicle. Repeat it after rebuilding the gameplay DLL to compare revisions within the same level. Omit `-Interrupt` for normal playback, or use `-Mode stock` or `-Mode loop` to compare the original pose switch with the continuously running tap loop. The script restores the configured mode and stores its report in the protected session folder.

```powershell
tools/le2-halcyon-run/skycar-liara.ps1 -Holder <session> -Mode pawn -Transition 13 -Interrupt
```

## Two crashes of 2026-11-26 (triage: lane BETA2, 2026-11-27; T53, the sequels' beta blocker B9)

Both in `BioP_Exp1Lvl2` on this lane's development runs; read from `%LOCALAPPDATA%\MEVR\crash-breadcrumbs(.prev).txt`, the
`crash-firstchance` copies and the run folders `sessions\20261126-195808-117-LE2-skycar-liara-lipsync` and
`...-203523-479-LE2-skycar-vrik` (no game run for the triage; the decompiles stay local).

**20:22:57, AV reading 0x4C at `MassEffect2.exe+0x8900E`** (host `e57e991924-dirty` built 15:22 from the lane's local test
host, its mod generation 1). The runner opened the Lair straight from the main menu (`console: open BioP_Exp1Lvl2` at
20:22:55.5); 2 s later, on the game thread, inside the engine's own code (frames 0-12 all in the exe, ours only the tick hook
that wraps the engine's tick, no script frames), while the chase level's actors were being initialised (the last
ProcessEvents: `AnimNode.OnInit` over `BioD_Exp1Lvl2_100Carchase`'s `BioPawn_1` and its skeletal mesh actors). The mod's last
writes were the camera shake's `CameraModifier.bDisabled` 2 s earlier in the menu world, handled safely across the load (its
log: "1 kept now hold another object ... left alone"). **Finding:** the run was the lip-sync experiment, whose locally rebuilt
chase packages "still failed during chase loading" (above); this is that failure, in the game's loader, not the mod. The
packages were restored and verified by hash the same evening. **[verify]** only if it comes back with the stock packages:
`open BioP_Exp1Lvl2` from the main menu three times on the stock files (and once without our ASI, to rule
the mod out).

**21:05:11, AV writing 0x8 at `MassEffect2.exe+0x58486B`** (host built 20:31:41 from the main checkout's `build-trilogy` at
about 5594689d with local changes, mod generation 7 hot-reloaded from the same tree; pid 70016, the launch of 20:54 in the
skycar-vrik run, after its `mevr load` of a Soldier's ChapterSave in the Lair at 21:01). Ghidra names the function
`UWorld::SpawnActor`: the fault is the store of the new actor into its level's actor array (`Level.Actors` with a null data
pointer, index 1): the level chosen for the spawn (the owner's outer, else the world's current level) had no actor array at
that moment. The call came from the mod's tick (`LE2MEVR_mod.7.dll+0x507843 -> +0x259856 -> +0x2568D3 -> +0x51B0F1`, then
ProcessEvent), `Engine.Actor.Spawn` on `SFXPlayerController_3`, during gameplay (the HUD, `PlayerMoveCombatOrExplore`,
first-person writes), 88 ms after the previous ProcessEvent (a hitch: streaming). **Not resolved:** which module asked. The
shadow copy `LE2MEVR_mod.7.dll` was deleted with its session and `build-trilogy\Release\LE2MEVR_mod.pdb` was rebuilt over the
next morning, so the four mod frames can't be named; the run's own `LE2MEVR.log` was overwritten by the 21:06 launch (the run
folder keeps the last launch's only). The modules that spawn on the player controller on ME2 by themselves: `game/ScopeCapture`
(an eye behind a scope; on by default), `game/Spectator` (off), `game/CollarCap` (off since fd7d0327), `game/SequelConversationWorld`
(a conversation in the world, off by default); by console: `mevr spawnarch`, `mevr hair spawn`. **[verify]** with the run that
would confirm it: the skycar-vrik steps again (the ChapterSave in the Lair, the chase) with `mevr calltrace 600 spawn` armed and
the log kept per launch; if it is ScopeCapture, its spawn waits until the world's current level is the persistent one and the
level's actor array is non-empty (a check before `Actor.Spawn`, journalled), which needs that run first.

**Lesson (tooling, not fixed here):** a crash in a hot-reloaded mod can only be resolved while that generation's PDB exists;
`plugin/ModLoader` copies the DLL but not its PDB. Copying the PDB beside the shadow copy, and keeping both when the session's
crash breadcrumbs name them, would make the next one resolvable (a host change on every game, ME1 included: for the owner).
**Done (lane BETA4, 2026-11-27, development hosts only):** each hot-reload generation in its own folder
`%LOCALAPPDATA%\MEVR\shadow\<GAME>MEVR_mod.<launch>.g<N>\` with its PDB and `generation.txt`, the newest 3 per game and
every one a crash report names kept (`plugin/ModLoader`, `core/ShadowGenerations.hpp`); `tools/le2-halcyon-run` keeps each
launch's logs and crash reports in `<session>\logs\launch-<request>\`; the skill `crash-triage` says how to resolve them.
