---
type: Gotcha
title: The fake headset's runtime pin in LE1MEVR.ini reached the host only as a change against its taken copy, so a stale copy sent ME1 to Virtual Desktop's runtime
description: ME1 runs on the fake headset came up flat (xrGetSystem -35, no head-tracked view) once settings-taken\LE1MEVR.ini held the SteamVR pin; fake-headset.ps1 now writes the pin into the shared settings.ini's [Debug.LE1] too.
tags: [test-loop, fake-headset, settings, le1, openxr]
status: stable
timestamp: 2026-12-11T21:10:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-11T21:10:00Z }
bitten: [2026-12-11]
---

# Symptom

| where | words |
|---|---|
| `%LOCALAPPDATA%\MELEVR\MELEVR_Log.txt` | `[XRRUNTIME] name='VirtualDesktopXR'`, `[XR] xrGetSystem (HMD): XrResult -35`, `[XR] session bring-up FAILED` |
| the mod's log (`LE1MEVR.log`, the session folder's copy) | no `openxr runtime: this process uses the manifest [Debug] openxrRuntime names: ...` line; heartbeats `host view: not a head-tracked world view`, `holsters: no head-tracked world view (menu, flat screen or VR off)` the whole run |
| `mevr pose covers` | every cover `off (auto; 0 found)`, look-at included: arm IK never drove first person |
| `mevr camera trace` | about 47 rows a second instead of 137, FOV 25 (the game's flat view) |
| `tools/fake-headset.ps1 -On` | says it pinned the runtime (`the game's OpenXR runtime pinned to SteamVR's manifest`) all the same |

Two ME1 A/B runs of 2026-12-11 (20:32, 20:56) were lost so; the run at 20:17, on the same tools, had VR.

# Cause

Since the three games' shared settings file (research/25 section 20) the host reads `[Debug] openxrRuntime` from
`%LOCALAPPDATA%\MEVR\settings.ini` (`plugin/HalcyonBridge.cpp` `StaticXrGetInstanceProcAddr`), not from the deployed
`ASI\LE1MEVR.ini`. The old file still reaches it, but only through `core/vr/SettingsFile.hpp` `Sync`: a key changed in
`LE1MEVR.ini` since its taken copy (`%LOCALAPPDATA%\MEVR\settings-taken\LE1MEVR.ini`) goes to `[Debug.LE1]`. The 20:17 run's
host took the pinned `LE1MEVR.ini` into that copy (written 20:19); the session restores put `settings.ini` back without the pin
but kept the copy with it. From then on `fake-headset.ps1 -On` wrote a pin that equalled the taken copy: no change, nothing
applied, and the statically linked loader took the machine's active runtime (Virtual Desktop's), which the null driver isn't on.

# Check

`grep -i openxrRuntime "%LOCALAPPDATA%\MEVR\settings-taken\LE1MEVR.ini" "%LOCALAPPDATA%\MEVR\settings.ini"` with the game closed
and the owner's `LE1MEVR.ini` holding no pin: a pin in the taken copy alone is this. In a run, the mod log's first lines:
`openxr runtime: this process uses the manifest ...` must be there.

# Fix in place

`tools/fake-headset.ps1` `Set-ModRuntime` (2026-12-11) writes the pin into the shared `settings.ini`'s `[Debug.LE1]` as well as
the old file, and `-Off` takes it out of the old file and puts back what the shared key held before (`shared-pin-undo.json` in the backup folder, 19dc457e; without a record only a pin equal to SteamVR's manifest goes); a run against a scratch Steam root (no LE1MEVR.ini there) never touches the shared file (`Set-SharedKey`: one line changed, every other byte kept; never
`WritePrivateProfileString` on the shared file). The stale line was taken out of the taken copy by hand. The sequels' runners
never met it: their prep writes `[Debug] shared = 0`, so the game reads its own file alone.

# Citations

- [research/71 section 3.5](../../../research/71-halcyon-and-camera-shake.md): the runs this cost.
- [The shared settings file](../../systems/settings-file.md).
- [tools/fake-headset.ps1](../../../tools/fake-headset.ps1), [core/vr/SettingsFile.hpp](../../../src/core/vr/SettingsFile.hpp).
