<!-- SPDX-License-Identifier: MIT -->
# The 3D cinema screen

Conversations and cutscenes on a stereo screen in the room. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Conversations and cutscenes on a 3D cinema screen

- LE1 conversations and cutscenes on a 3D cinema screen ([research/52](../../research/52-cine-3d-screen.md); `[Cinematics]` in
  `ASI\LE1MEVR.ini`, on by default; our menu's Comfort > Conversations and cutscenes: In VR / 3D screen / Flat screen): a VR cine
  renders both Stereo 2 passes at the game's own projection from two parallel cameras on the director's camera (head look and
  lean parked; `PlanStereo`'s screen branch, mode 1) and each eye's render goes on its own quad (eye visibility) at one pose,
  fixed in the room by `PlacePanel` (`widthM` 2.9, `distanceM` 3.5: 45 degrees, the typical shot's own angle; since the
  owner's first headset trial, 2026-11-06, research/52 "In the headset"). Each eye drops `depth / (1 + depth)` of its width on
  opposite sides, which puts infinity `depth` (1.0% of the width; 1.5% was cross-eyed) behind the screen; the cameras' distance
  follows each shot's lens (planned at most 80 degrees: a conversation's first frame reports the gameplay window) so the scene
  `convergeM` (0.8 m at 100 units per metre; 1.2 until 2026-11-12) away lands on the plane; infinity's disparity is capped at 80%
  of the eye distance (`core/vr/CineScreen`, unit-tested); the render hook scales the cameras' spacing to the lens the frame is
  drawn with (`MetricPass::lensTan`, `ScreenLensScale`: the plan knows only the previous frame's lens, so a scene's start used
  gameplay's). **The game's UI stands on its own layer** (`uiLayer`, `uiForwardM` 0.5 m in front of the screen: the HUD panel,
  cut to the band, `OverlayFrame::screen*`; the game pointer on that plane, `CineScreenPointerPlane`): in the eye images the
  crop put the wheel and subtitles behind the faces they cover, which crossed the eyes (research/52 "Cross-eyed", measured with
  `tools/cine-screen-check.py`). The screen shows the eye image's middle 16:9 band (`aspect`; 0 = the whole, nearly
  square image) and runs at the headset's rate (`fullRate`; 0 = Halcyon's `cineFpsCap`, half the display rate). `[MEVR]` seams
  in xr_session.cpp (decision, park, projection, lean, plan, submit, the pace, and the conversation movie at its authored size
  instead of Halcyon's half-size VR layout: the wheel 1.75x larger); host `plugin/CineScreen`. Logs `cine screen:`, `[VRSTATE]
  ... -> 3D screen (MEVR)`; snapshot `"cineScreen"`. It stays where the sequence began (`overlay::ScreenPanelSettings`: one kind for
  conversations and cutscenes, 3 s gaps, no follow). **It faces the body, not the eyes** (the owner's tester, 2026-12-20: it "will
sometimes start at the current head position instead of the body position"): it is placed along `world_panels::BodyYaw`
(`core/vr/BodyHeading`, unit-tested: the head's heading pulled halfway toward the hands, game/BodyFollow's rule, through
`ik::BodyYaw`'s 0.6 rad deadzone, updated while a head-tracked view is on screen and so held through a scene), at the eyes'
height and place; before the first head-tracked frame, the head's heading. Log `world panels: ... heading N deg (the body's)`.
Not run in the game yet. **A floor and a horizon around it** (`backdrop`, `backdropBrightness`;
  research/52 "A floor and a horizon"): `plugin/CinemaBackdrop` + `CinemaBackdropDraw`, a projection layer under the screen, every
  pixel's ray meeting the floor at the player's real floor or the sky; procedural until the game's textures are cached; offline
  `mevr-cinema-preview`; log `cinema backdrop:`, swapchain `backdrop`. **A dip from black** when the view changes between the world,
  the screen and a cinematic's flat movie (`fadeS` 0.35 s, 0 off; `core/vr/TransitionFade`, host `plugin/TransitionFade`: the frame's
  last layer, a head-locked black quad; log `transition fade:`).
- **ME3's prologue titles and text crawl go on the screen too** ([research/109](../../research/109-me3-cinematics-flat-and-titles.md)
  section 2, 2026-12-03): the `OpeningTitles` movie (focused) and `BioSFHandler_IntroText` (the "In 2157..." crawl, open but never
  focused) play over a live scene with a gameplay camera, which Halcyon's LE3 renderer drew into each eye of the world. The mod
  sends `world_ui::State::titles` (`game/WorldUi.cpp`, `le3_gui::IntroText`), the renderer puts the frame on the 3D screen as
  the title screen's (`MevrBridge::TitlesOnScreen`, `d3d_capture.cpp`). Logs `world ui: the game's opening titles|intro text
  crawl`, `cine screen: the game's opening titles are up`.
