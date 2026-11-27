<!-- SPDX-License-Identifier: MIT -->
# LE2 Skycar chase research

The first-person cockpit runs during the Lair of the Shadow Broker taxi chase. The mission still possesses `SFXVehicleHover_TaxiCab`. The replacement cabin follows the native chassis, and the driver camera and orange electronics are enabled by `[Experimental] SkycarFirstPerson=1` with the fitted taxi and `SkycarCockpit.sky` installed locally.

## Driving controls

| Control | Current behavior | Verification |
| --- | --- | --- |
| Holographic steering grips | Squeeze near either side and turn the held grip around the hub. Both hands can contribute. The grips rotate through ±17° at full steering input. The center hub stays fixed. | The offline controller and renderer test passed two-handed capture, a turn to full right, release on recenter, rejection of an off-grip squeeze, and foreground occlusion. The cockpit was rendered in the native chase fixture with a simulated headset. Physical wheel steering through the chase remains unverified. |
| Shepard’s hands | The Skycar supplies its seat and moving grip targets to Mako V1’s seated VRIK. A squeeze near either grip blends the corresponding wrist onto the handle with the thumb up and curls the fingers around it. Released hands follow their controllers in the Skycar’s first-person view. | In the native chase replay the parked Shepard mesh updated continuously, both hands took and released their grips, and the measured held palms landed within 3 cm of their anchors. Physical-headset comfort and fit across different armor remain open. |
| Right trigger and left trigger | The generic vehicle bridge forwards the native trigger pair. It has no Skycar-specific accelerator or brake binding. | The taxi’s update uses the controller’s boost flag, its thrust reserve, and a forward force. The regular propulsion and braking paths still need to be traced in a live drive before mapping separate accelerator and brake inputs. |

`SkycarControls` converts a held controller’s radial movement into the game’s left-stick steering axis. It feeds the same normalized steering value back to the holographic grips. Releasing both grips hands steering back to the normal input. Recenter, a vehicle replacement, loss of tracking, and leaving the driving mode clear the grab state.

The desktop mirror uses the finished VR eye while the fitted taxi is driven. The Direct3D test confirmed a 17° grip rotation at full right steering and an exact RGB match between the eye and its desktop mirror at 1280×720 and at 1600×720 with side bars. The corrected mirror still needs a live chase check. EA's launcher timed out before Mass Effect 2 started on the follow-up launches.

## Driver hand fit and trigger layout

- Each grip supplies a palm anchor and handle tangent at the angle used to render the hologram. The shared solver uses the equipped Shepard mesh’s knuckle position and palm normal to seat the fist. The index finger starts at a half curl and can close farther with the trigger. The fixed center hub has no hand target. Check wrist alignment and finger clearance at neutral and full lock against the grip’s actual thickness.
- Use the fitted cockpit cushion and footwell to place the pelvis, knees and feet. The parked Shepard pawn retains its equipped body. First-person placement hides its skinned attachments and restores its placement and visibility when the taxi, tracking or first-person view goes away.
- Map physical RT to acceleration and physical LT to braking while the local player drives the fitted taxi. Measure the native forward input, speed cap, and boost reserve in the chase. Establish whether the taxi has a native brake input and whether releasing it preserves the scripted pursuit speed and recovery behavior. Keep the brake active when both triggers are held.
- Check each hand alone, both hands together, hand-off during a turn, and release and re-grab. Verify that a seated player can reach both grips at neutral and full lock. Use native vehicle speed and chassis direction to verify that the triggers accelerate and slow the taxi while the hands remain latched. Repeat at a checkpoint reset and through chase exit, recenter, and menu changes.

## Passengers and original cues

- Liara sits beside Shepard. The chase’s active conversation takes precedence over her menu-tap loop. The simulated-headset test exercised a stock line ending normally and a second line being interrupted. The test confirmed the return to the background loop in both cases.
- The rear passenger uses the selected squadmate’s appearance and the stock right-rear seated pose. Garrus and Tali were checked in the chase fixture.
- Lip-sync research found both original FaceFX variants in each of the five localized chase packages. The live conversation exposed the expected facial track name. The cabin double lacked a working native FaceFX instance, and the packages with baked skeletal face clips still failed during chase loading after a clip-parenting fix. The locally installed chase files were restored and verified by hash. Visible lip sync remains open.

The host source and authored seat scripts are tracked for the prototype. Cooked game packages, the cockpit payload and test captures are local artifacts. There is no Skycar deployment in the public installer.
