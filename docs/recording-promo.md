# Recording and streaming: the streamer view (ME1, ME2, ME3)

The streamer view (the spectator camera, [research/49](../research/49-spectator-camera.md)) renders a normal 16:9 picture
of the VR experience: the world from a smoothed head pose (or a camera you place), as wide as the headset's own field of
view, with the HUD panel, the hand reticle, the sights, the wrist and gun pieces, the omni-tool's screens, the interaction
label and the Mako's controls drawn where the eyes see them. It replaces the one-eye mirror in the game's desktop window,
so any screen recorder or streaming tool records it, at about 60 frames a second. It is a third scene render, drawn
without the eyes' occlusion culling, so it costs some frame rate: turn it on only to record.

What it costs in the headset (measured on an RTX 4090 at 90 Hz, research/49 "The sequels' cost"): ME1 nothing visible (the
render thread 2.1 to 4.5 ms); ME2 nothing visible either (89 to 88.6 fps, no missed frames); ME3 about 85 to 76 fps, because
ME3's two eyes alone already fill its frame. ME3 captures 30 pictures a second by default for that reason; on ME1 and ME2 it
captures 60.

## Turn it on

In the game: our menu's **Display > Streamer desktop**, and **Streamer desktop field of view** (Headset, 100, 90 or 85 degrees).

Or in `%LOCALAPPDATA%\MEVR\settings.ini` (the three games' settings file):

```ini
[Spectator]
enabled = 1
fovDeg = auto       ; the headset's whole horizontal field (a number: that many degrees)
fovMaxDeg = 120     ; auto's cap: a flat 16:9 picture wider than this stretches its edges
presentHz = 60      ; the window's rate while it shows the picture (0: the renderer's mirror rate)
captureHz = 60      ; pictures rendered a second (ME3's default 30)
queryWait = 0       ; ME2's default: no occlusion-query wait while it captures (1 the game's, ME3's default; 71 fps on ME2)
width = 1920        ; the picture's size; 3840 and 2160 for 4K
height = 1080
camera = head       ; head | free
smoothS = 0.25      ; the head camera's smoothing, seconds (0: the raw head)
```

The mod re-reads the file within a second. Or, without touching the file, from a shell in the repository:

```powershell
tools/console.ps1 "mevr spectator on"
```

`mevr spectator off` turns it off again (the console's on/off holds until `enabled` in the file changes).

The head camera follows the player's view in gameplay, with the omni-tool's screens up and in conversations and scenes shown
in the world; in cutscenes and conversations on the 3D cinema screen, and in menus, it shows the game's own camera.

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
| `mevr spectator head` | The smoothed head camera (the default). |
| `mevr spectator at X Y Z YAW PITCH` | A fixed camera in the world: units and degrees. `mevr loc` prints the pawn's place to start from. |
| `mevr spectator at` | Freezes the camera where it is now. |
| `mevr spectator follow RIGHT FORWARD UP [LOOKUP]` | Follows the pawn from that offset in metres in its heading, looking at the pawn LOOKUP metres above its origin (1 by default). `follow -0.6 2.2 0.4` films Shepard from the front left. |
| `mevr spectator loc` | Prints where the camera is. |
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
