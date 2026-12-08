<!-- SPDX-License-Identifier: MIT -->
# mevrfake: our SteamVR fake headset (research/125)

A SteamVR driver that stands in for a wired headset with nobody at the machine. It runs in **driver direct mode**:
SteamVR's compositor hands it every finished frame and it times the "panel" with a clock, so a session holds its rate
(90 Hz) whatever the desktop and the monitor do. SteamVR's own null driver presents through a desktop window instead and
falls to 31 fps, with stalls of seconds, when nobody is at the machine (gotchas/fake-headset-thirty-fps-gpu-idle-clock).
The game still goes through SteamVR's OpenXR runtime and compositor; only the last step, the panel, is ours.

## Use

```powershell
cmake --build build --config Release --target mevr-fake-headset   # or tools/build.ps1 -Tree build -Target mevr-fake-headset
tools\fake-headset.ps1 -On -Driver mevrfake -HeadsetProfile psvr2        # copies, registers, forces it; restarts SteamVR
tools\fake-headset.ps1 -Status
tools\fake-headset.ps1 -Off                                              # unregisters it, puts every key back
```

`prep.ps1` (ME2/ME3) and the LE1 session pass `-FakeDriver mevrfake -HeadsetProfile <name>` through (see their headers).

**A moving head through SteamVR** (research/125 section 7): the driver plays a pose recording's head, so SteamVR's tracking,
prediction and compositor see the motion as with a real head. The mod's replay then gives only the hands and sticks:

```powershell
tools\fake-headset-head.ps1 -Path <file.mevrrec>                 # looping; -Once to play it once; -Stop for the still head
tools\replay.ps1 -Path <same file> -Loop -NoHead [-Inputs]          # the controllers (and sticks), not the head
```

The two loops start a moment apart, so the hands trail the head by that much; the driver's log says `head: playing ...`
and every 10 s how many poses it sent.

## Files

| file | what |
|---|---|
| `Driver.cpp` | the provider, the headset (`ITrackedDeviceServerDriver`), the display (`IVRDisplayComponent_003`) and driver direct mode (`IVRDriverDirectModeComponent_009`) |
| `../../src/core/vr/FakeHeadset.*` | the pure part: profile JSON, projection tangents, the vsync clock and the late-frame policies (`PanelPacer`), a recording's head (tests/Main.cpp `TestFakeHeadset`) |
| `../fake-headset-head.ps1` | tells the driver which recording's head to play (`head.request`) |
| `profiles/*.json` | headsets: `eyeWidth`/`eyeHeight` (the recommended render size), `panelWidth`/`panelHeight`, `hz`, `ipdMm`, `fovDeg` (the left eye's out/in/up/down; the right mirrors), `vsyncToPhotonsMs`, `composite` (`copy` or `none`), `trackingSystem` (the real headset's: it ends SteamVR's OpenXR system name, `SteamVR/OpenXR : <it>`, from which the mod picks its colour profile and its frame wait, so it must match the real one), `provisional`, `source` |
| `driver.vrdrivermanifest`, `resources/settings/default.vrsettings` | SteamVR's driver folder files (`enable` false until fake-headset.ps1 sets it) |

The CMake target `mevr-fake-headset` (the DLL is `mevr-fake-headset-driver`) assembles `<build>/mevrfake/` (bin/win64/driver_mevrfake.dll, the manifest, settings and profiles); fake-headset.ps1
copies it to `%LOCALAPPDATA%\MEVR\fake-headset\driver\mevrfake` and registers that copy, so a rebuild never meets a DLL
SteamVR holds.

## Settings (`steamvr.vrsettings`, section `driver_mevrfake`)

`enable`, `profile` (a name in resources/profiles), `profilePath` (an absolute path wins), `vsyncEvents` (false: SteamVR
times its vsync from PostPresent's return, as ALVR's driver lets it; true: the driver also sends `VsyncEvent`).

`gpuLoadMs` (`fake-headset.ps1 -GpuLoadMs`; 0 none): extra GPU work at each present, standing in for a wired headset's
runtime holding the GPU at its frame sync (research/125 7b: the PS VR2's compositor itself costs 0.6 ms); copies between two
panel-sized textures, as many as timestamp queries say the target needs. Change it while a
session runs with `tools\fake-headset.ps1 -SetGpuLoadMs <ms>` (`gpuload.request`), so one launch alternates loads; the 10 s
`present:` line says wanted, measured and the copies.

`latePolicy` (`hold`, `adaptive`, `free`), `reportAsync`, `appThrottling`: attempts to let a late app run at its own rate as
SteamVR's own direct mode does. **None changes anything** on SteamVR 2.19.6 (research/125 "Late frames"): the compositor
presents to the driver on time every vsync and holds the late app itself. Kept as the record; leave them at their defaults.

## How it paces

`PostPresent` blocks until the next vsync of `VsyncClock` (origin at the driver's start, period 1/hz; a frame that comes
late lands on a later vsync, as on a panel): a high-resolution waitable timer to 0.8 ms before, then a spin. The process
opts out of Windows' power throttling. With `composite: copy`, `Present` copies both eyes into a panel-sized texture, so the
GPU does some of the work SteamVR's own distortion pass would.

Its log, `%LOCALAPPDATA%\MEVR\fake-headset\driver.log`, says which process loaded it, the profile, the D3D11 adapter, every
swap texture set, and every 10 s: presents a second, vsyncs without a new frame, presents doubled on one vsync, and the
timer's wake error (median, p99).

## What it is not

SteamVR's own direct mode (the PS VR2, an Index, a Bigscreen Beyond: a real panel through the GPU driver) cannot be faked
without a display. Driver direct mode is what Steam Link and Virtual Desktop use; the app-facing timing matched the PS VR2
in the real captures (xrWaitFrame returning at once), but the last step differs. research/125's gates say how close it is:
90.0 fps unattended for frames that fit the period (gate A), the PS VR2's app-facing timing there (gate B). **A frame
longer than the period** is held in xrEndFrame and runs at 45 fps (SteamVR does no reprojection in driver direct mode),
where the real PS VR2 and Beyond run it free (82.5 fps at 11.5 ms of work): do not read late-frame pacing from this driver.
No driver can change that: in driver direct mode SteamVR's compositor holds the late frame before the driver sees it
(research/125 "Late frames").

Licences: our code, MIT. `third_party/openvr/openvr_driver.h` is Valve's (BSD-3-Clause). Valve's samples/drivers/simplehmd
and ALVR's `OvrDirectModeComponent` (MIT) were read for the call order; nothing was copied.
