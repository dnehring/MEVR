<!-- SPDX-License-Identifier: MIT -->
# LE2 Skycar chase research

The first-person cockpit runs during the Lair of the Shadow Broker taxi chase. The mission still possesses `SFXVehicleHover_TaxiCab`. The replacement cabin follows the native chassis, and the driver camera and orange electronics are enabled by `[Experimental] SkycarFirstPerson=1` with the fitted taxi and `SkycarCockpit.sky` installed locally.

## Driving controls

| Control | Current behavior | Verification |
| --- | --- | --- |
| Holographic steering grips | Squeeze near either side and turn the held grip around the hub. Both hands can contribute. The grips rotate through ±17° at full steering input. The center hub stays fixed. | The offline controller and renderer test passed two-handed capture, a turn to full right, release on recenter, rejection of an off-grip squeeze, and foreground occlusion. The cockpit was rendered in the native chase fixture with a simulated headset. Physical wheel steering through the chase remains unverified. |
| Shepard’s hands | The grip targets measure the controllers’ poses. The seated driver has no Skycar hand IK or finger pose tied to those targets. | Inspecting the host and arm IK paths confirmed the missing connection. |
| Right trigger and left trigger | The generic vehicle bridge forwards the native trigger pair. It has no Skycar-specific accelerator or brake binding. | The taxi’s update uses the controller’s boost flag, its thrust reserve, and a forward force. The regular propulsion and braking paths still need to be traced in a live drive before mapping separate accelerator and brake inputs. |

`SkycarControls` converts a held controller’s radial movement into the game’s left-stick steering axis. It feeds the same normalized steering value back to the holographic grips. Releasing both grips hands steering back to the normal input. Recenter, a vehicle replacement, loss of tracking, and leaving the driving mode clear the grab state.

## Driver hand fit and trigger layout

- Use one palm anchor and handle tangent per side, transformed by the rendered steering angle. Supply those moving targets to the shared seated arm IK and `core/ik/HandleHold`. Author the finger curl around the thickness of each grip and keep the index finger free to pull its trigger. Check that the wrists follow the curve through a turn and leave enough clearance from the dash, fixed hub, and knees.
- Map physical RT to acceleration and physical LT to braking while the local player drives the fitted taxi. Measure the native forward input, speed cap, and boost reserve in the chase. Establish whether the taxi has a native brake input and whether releasing it preserves the scripted pursuit speed and recovery behavior. Keep the brake active when both triggers are held.
- Check each hand alone, both hands together, hand-off during a turn, and release and re-grab. Verify that a seated player can reach both grips at neutral and full lock. Use native vehicle speed and chassis direction to verify that the triggers accelerate and slow the taxi while the hands remain latched. Repeat at a checkpoint reset and through chase exit, recenter, and menu changes.

## Passengers and original cues

- Liara sits beside Shepard. The chase’s active conversation takes precedence over her menu-tap loop. The simulated-headset test exercised a stock line ending normally and a second line being interrupted. The test confirmed the return to the background loop in both cases.
- The rear passenger uses the selected squadmate’s appearance and the stock right-rear seated pose. Garrus and Tali were checked in the chase fixture.
- Lip-sync research found both original FaceFX variants in each of the five localized chase packages. The live conversation exposed the expected facial track name. The cabin double lacked a working native FaceFX instance, and the packages with baked skeletal face clips still failed during chase loading after a clip-parenting fix. The locally installed chase files were restored and verified by hash. Visible lip sync remains open.

The host source and authored seat scripts are tracked for the prototype. Cooked game packages, the cockpit payload and test captures are local artifacts. There is no Skycar deployment in the public installer.
