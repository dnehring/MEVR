# Recording and streaming: the streamer view (ME1, ME2, ME3)

The streamer view ([research/49](../research/49-spectator-camera.md)) shows a stabilized 16:9 first-person picture of the
VR experience in the game's desktop window (replacing Halcyon's one-eye mirror), so any screen recorder or streaming tool
records it cleanly at about 60 frames a second.

By default (`[Spectator] source = eyes`), it reprojects the already-rendered left and right VR eyes directly on the GPU —
with **no third scene render** and minimal frame-rate cost on ME1, ME2 and ME3:

- **Genuine first person everywhere:** because it reads the headset's own rendered eyes, it always matches what you see — on
  foot, inside the Mako, Hammerhead and Skycar cockpits (with full post-processing and cockpit geometry), in first-person
  conversations, and with wrist/room omni-tool screens.
- **Both eyes' horizontal width + vertical perspective (`view = full`):** combines the left and right eyes' outer horizontal
  fields (right eye across the centre and right with zero ghosting; left eye blended smoothly at the outer nasal seam) and
  uses a smooth cubic vertical extension that keeps the centre 1:1 (round faces and straight verticals) while preserving the
  upper and lower view (hands, weapons, cockpit instruments) in 16:9.
- **Border-free stabilization (`stabilize = gentle`):** levels head roll and smooths small head shake without ever showing
  black borders, with our HUD panel, hand reticle, gun sights, power/weapon wheels and menus composited in exact lockstep.
- **Clean cutscenes and menus:** when the game displays the 3D cinema screen (cutscenes, conversations, title screen, flat
  menus), the screen quad and its subtitles/HUD pass straight through aspect-fitted at full quality.

The older third-render `SceneCapture2D` camera stays available automatically for external/free-cam filming
(`mevr spectator at` / `follow`) or explicitly via `[Spectator] source = capture`.

## Turn it on

In the game: our menu's **Display > Streamer desktop**, **Streamer desktop view** (`Full`, `Wide`, or `Tight`), and
**Streamer desktop stabilization** (`Off`, `Gentle`, or `Strong`).

Or in `%LOCALAPPDATA%\MEVR\settings.ini` (the three games' settings file):

```ini
[Spectator]
enabled = 1
source = eyes       ; eyes (default, GPU eye-view mirror) | capture (SceneCapture2D 3rd render)
view = full         ; full (default: binocular + vertical-preserving) | wide (rectilinear) | tight (90 deg rectilinear)
stabilize = gentle  ; off | gentle (default: roll leveling + light damping) | strong
presentHz = 60      ; the window's rate while it shows the picture (0: the renderer's mirror rate)
width = 1920        ; the picture's size; 3840 and 2160 for 4K
height = 1080
```

When `source = capture` or `camera = free` (`mevr spectator at` / `follow`), the capture keys (`fovDeg`, `fovMaxDeg`,
`captureHz`, `queryWait`, `smoothS`, `format`) apply as before.

The mod re-reads the file within a second. Or, without touching the file, from a shell in the repository:

```powershell
tools/console.ps1 "mevr spectator on"
```

`mevr spectator off` turns it off again (the console's on/off holds until `enabled` in the file changes).

## Record with OBS

- **Game Capture** of `MassEffect1.exe` records the backbuffer at its full size. The backbuffer is the per-eye render size
  (about 2824x2880 on the PS VR2), so the 16:9 picture sits in a black letterbox: crop it in OBS (Alt-drag the source's
  edges, or the source's Crop filter) to the picture's rows, and set the canvas to 1920x1080 or 3840x2160.
- **Window Capture** works too but records the window at its on-screen size, which is usually smaller than the backbuffer.
- Record at 30 or 60 fps. Recording on the same GPU costs encoder time; NVENC is the cheapest.

## Stills

```powershell
tools/snapshot.ps1 -Spectator
```

writes `%LOCALAPPDATA%\MEVR\snapshots\<stamp>-spectator.png` (the picture at its render size) beside the eye snapshots.
`-Spectator` turns the camera on through the console first if it is off.

## Camera placement

| Command | What it does |
|---|---|
| `mevr spectator head` | Returns to the first-person streamer view (eye-mirror by default). |
| `mevr spectator eyes` / `capture` | Switches between the GPU eye-view mirror and the `SceneCapture2D` 3rd render. |
| `mevr spectator view full\|wide\|tight` | Switches the eye-mirror's 16:9 framing live. |
| `mevr spectator stab off\|gentle\|strong` | Switches the eye-mirror's stabilization live. |
| `mevr spectator at X Y Z YAW PITCH` | A fixed `SceneCapture2D` camera in the world: units and degrees. `mevr loc` prints the pawn's place to start from. |
| `mevr spectator at` | Freezes the free camera where it is now. |
| `mevr spectator follow RIGHT FORWARD UP [LOOKUP]` | Follows the pawn from that offset in metres in its heading, looking at the pawn LOOKUP metres above its origin (1 by default). `follow -0.6 2.2 0.4` films Shepard from the front left. |
| `mevr spectator loc` | Prints where the capture camera is. |
| `mevr spectator status` | What it is doing. |

Run each through `tools/console.ps1 "<command>"`.

## Filming a session from outside

1. Record the session in the headset: Home (game focused) or `tools/record.ps1 -Seconds 60`.
2. Later, replay it with its inputs, so the hands, the gun and the holster draws repeat: `tools/replay.ps1 -Inputs`.
3. Place the camera: `tools/console.ps1 "mevr spectator follow -0.8 1.6 0.3"` (hands on the gun, a holster draw, the vent),
   or `mevr spectator at ...` beside the Mako's seat for the cockpit.
4. Record the window. `tools/replay.ps1 -Stop` ends the replay.

The free camera shows Shepard with the head. The head camera hides the head meshes for its own picture's sake; the eyes never
see them anyway.
