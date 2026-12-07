<!-- SPDX-License-Identifier: MIT -->
# Room stability of the Mass Effect front end and 3D cinema screen

2026-12-06 · LE1 MEVR 0.5.1+7d415f3f0a · SteamVR null headset

## Screen and requirement

The Mass Effect front end with Resume, Start New Career and Load Career appears on the same room-fixed screen used for cinematics. The frame and its native UI should stay steady against the room as the player turns and stops. The screen has one OpenXR quad per eye, sharing a world-space pose. MEVR draws the floor and stars in a separate projection layer behind them. Native UI can appear on a third quad just in front of the screen. [Front-end design](56-start-and-front-end.md) · [Cinema screen](52-cine-3d-screen.md) · [LE1 composition](../src/halcyon/le1/xr_session.cpp)

An earlier front-end variant let headset motion pan the game's camera inside a fixed screen. The current 3D front-end path parks headset look and aim and keeps the director's camera. The cinema panel placement shares an anchor between conversations and cutscenes and uses a follow threshold of zero. [Earlier front-end diagnosis](56-start-and-front-end.md#the-front-end-on-the-3d-screen-2026-11-05-second-pass) · [Panel placement](../src/plugin/WorldPanels.cpp)

## Main-menu replay

The protected run booted the installed build, pressed Enter once at the title, observed the front-end camera flight (mode 6), and stopped at the main menu (mode 7). The compositor used SteamVR's null driver. The test supplied a smooth yaw sweep of ±25° to the renderer with no button or stick input. [Composite capture](../scratch/steamvr-menu-replay/cinema-front-end-20261206-193010/2026-12-06_19-31-06-743-left.png) · [Run log](../scratch/steamvr-menu-replay/cinema-front-end-20261206-193010/LE1MEVR.log)

- Across eight captures from −24.99° to +24.22°, the stereo quads shared the same pose at `(0, 0, −3.50)` m. Their left and right crop rectangles stayed constant. The native UI layer held its pose at `(0, 0, −3.00)` m. The placement log recorded one anchor for the boot, title and main menu. [Pose samples](../scratch/steamvr-menu-replay/cinema-front-end-20261206-193010/cinema-pose-check.json)
- All samples had head look and head aim parked. The left-eye picture varied by at most 1.76 out of 255 mean absolute RGB levels from the first frame over the sampled 6.5 seconds. This is an aggregate pixel check. The title's animation also runs during the sweep. [Pixel samples](../scratch/steamvr-menu-replay/cinema-front-end-20261206-193010/cinema-pixel-check.json)
- The replay substitutes the views returned to MEVR. SteamVR's compositor still receives a stationary null-headset pose. This checked MEVR's submitted placement and source images during a turn. Physical room-relative judder remains unverified. Cleanup restored the original SteamVR and game settings, installed ASI, 30 saves and Virtual Desktop as the system OpenXR default. [Replay code](../src/plugin/TestLoop.cpp)

## Tilt and translation replay

A second protected run used a 16-second recording with independent pitch, roll and side-to-side segments, then combined up/down and forward/back movement. It preserved the 64 mm eye separation and included a floor height for every sample. The captured peaks were 19.05° pitch, 17.89° roll, and translations of 16.6 cm sideways, 11.6 cm vertically and 19.3 cm fore/aft. Both screen quads kept exactly the same pose in all 16 captures and camera head-look stayed off. [Recording](../scratch/steamvr-menu-replay/cinema-tilt-and-lean.mevrrec) · [Measured poses](../scratch/steamvr-menu-replay/cinema-motion-20261206-193704/motion-pose-check.json)

The native menu text sits on a quad 0.50 m toward the viewer from the screen. During a lateral lean it moved up to 2.4 cm sideways in app space. The measured position agreed with the line from the fixed screen to the current eye center within 0.005 mm. This is the viewer-relative correction that keeps the nearer UI aligned with the screen for the current viewpoint. Its motion is a separate observable from the two cinema quads. Physical compositor behavior remains open. [UI placement](../src/core/vr/CineScreen.cpp)

## Text at screen depth

A repeat of the tilt-and-lean run kept the UI layer enabled and temporarily set `[Cinematics] uiForwardM = 0`. All 16 captures show the text and both stereo quads at the same fixed pose and size. The text remained visible over the picture in the composed capture. With the usual 0.50 m offset the prior run measured 2.4 cm of sideways UI correction. Co-placement removes that dependency on the current head pose. A front-end-only change would preserve the dialogue and subtitle depth chosen for cinematics. The original settings were restored after the replay. [Pose comparison](../scratch/steamvr-menu-replay/cinema-ui-on-screen-20261206-194045/ui-plane-check.json) · [Composite](../scratch/steamvr-menu-replay/cinema-ui-on-screen-20261206-194045/2026-12-06_19-41-48-302-left.png) · [Cinema UI depth rationale](52-cine-3d-screen.md#cross-eyed-measured-across-shots-2026-11-12)

Two further changes are worth isolating. The backdrop recomputes its floor height from the current eye height and the runtime's floor sample, although the screen holds its anchor. Latching the floor in the screen's reference space for a showing would remove this separate source of relative motion. LE1's event pump also skips OpenXR reference-space change notices. For a runtime origin change with a valid transform, rebasing the cinema anchor at the announced display time would preserve room placement. Both need separate evidence on the affected runtime. [Backdrop floor](../src/plugin/CinemaBackdrop.cpp) · [LE1 event pump](../src/halcyon/le1/xr_session.cpp) · [OpenXR space-change event](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrEventDataReferenceSpaceChangePending.html)

## Trilogy headset test setup

LE2 and LE3 share the same cinema UI placement function as LE1. Recent installed-build logs showed the UI layer 0.50 m in front of the picture during an LE2 conversation and an LE3 cutscene. The local test now sets `[Cinematics] uiForwardM = 0` once for all three games. Each game resolves the shared value, so the UI sits at the screen plane whenever that game uses the 3D cinema display. The pose replay above exercised LE1. Physical headset validation remains open for all three. [Sequel cinema UI](../src/plugin/SequelCinema.cpp) · [Local configuration receipt](../scratch/steamvr-menu-replay/headset-check-trilogy-20261206-200106-343/receipt.json)

## Remaining diagnosis

- Compare the screen edge, native menu text and MEVR's room grid or stars during the same turn on an affected SteamVR headset. Repeat with the cinema backdrop disabled to isolate its projection layer, then try the frame-wait Auto → Late → Auto comparison at fixed refresh rate with compositor timing. Issue #3 mentions stars juddering in a conversation. MEVR's own starfield is visible in this run, so the report alone cannot identify which layer moved. [Issue #3](https://github.com/dnehring/MEVR/issues/3) · [Valve compositor timing](https://github.com/ValveSoftware/openvr/wiki/Compositor_FrameTiming)
- A moving synthetic headset driver can put repeatable motion on the compositor side of the boundary. The existing replay remains useful for placement and texture checks inside the app. [Valve sample HMD driver](https://github.com/ValveSoftware/openvr/blob/master/samples/drivers/drivers/simplehmd/src/hmd_device_driver.cpp)
- The earlier replay runs exercised the MEVR Settings overlay after loading a save. The duplicate-placement and backdrop changes from those runs were withdrawn from this work. [Settings overlay evidence](../scratch/steamvr-menu-replay/room-stability-20261206-191757/paused/samples.json)
