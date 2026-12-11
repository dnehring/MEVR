<!-- SPDX-License-Identifier: MIT -->
# Build

What CLAUDE.md's Build section held beyond its short rules. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Cold builds and the third-party cache

- **Cold builds** (lane BLD, 2026-11-17): every project compiles its sources in parallel (MSBuild's multi-tool task,
  `CMAKE_VS_GLOBALS` at the top of `CMakeLists.txt`; before, each project's files went through one cl.exe in turn), and
  the third-party libraries (LExSDKv2's SDKs, the OpenXR loader, FreeType, RmlUi) come from a prebuilt cache in
  `%LOCALAPPDATA%\MEVR\build-cache` (`tools/cmake/ThirdParty.cmake`: keyed by the submodules' commits, never with local
  changes, the compiler, Windows SDK, flags and those settings; a configure without an entry builds it once, about a
  minute, under a lock; Release only: `-DMEVR_THIRDPARTY_CACHE=OFF`, and CI, build them from source; a submodule folder that
  isn't its own checkout builds from source, and entries unused for 3 days are deleted: until 2026-11-23 such a folder keyed
  on the superproject's commit and the cache grew 0.9 GB per commit, gotchas/run-data-fills-the-disk). The binaries are
  the same (sizes, sections, exports compared). A fresh worktree's cold configure and build, quiet machine: build-trilogy 610 s
  before, 384 s with the parallel compiles, 324 s with the cache too (392 s when its configure first builds the entries);
  build-mono about 600 s, 183 s, 165 s. The rest is our own sources compiled per game (about 40% of the compiler's time
  is second and later compiles of a file); it is CPU-bound now (about 19 compiles at once on 24 threads). While a game runs,
  build at Idle priority on the efficiency cores only (`tools/build.ps1` finds them from the CPU sets: on the dev machine's
  i9-12900K logical processors 16-23, mask FF0000): `$env:CL_MPCount=8; cmd /c start "" /b /low /affinity FF0000 /wait cmake
  --build <dir> --config Release --parallel 2 -- -nodeReuse:false -p:EnforceProcessCountAcrossBuilds=false` (a reused MSBuild
  node keeps Normal priority and every core; MSBuild, cl and link inherit the mask). **Idle priority alone is not enough**
  (the owner's ME2 reports of 2026-12-10, "CPU frame time going absolutely berserk"): two trees building at Idle across all
  24 logical processors (4 projects x 8 compilers) took ME2 on the Normandy from 76 to 22 fps in three minutes, the render
  thread's every step 3-4x slower with the same draws (the P-cores' SMT siblings, the shared cache and the turbo budget
  aren't priorities). Builds confined to the E-cores leave the P-cores to the game. **`CMakeLists.txt` no longer sets `EnforceProcessCountAcrossBuilds`** (2026-11-19): a build killed mid-compile
  leaked the machine-wide compile slots it shared, and every later build hung with no cl.exe running
  (gotchas/msbuild-cross-build-semaphore); a tree configured from an older commit still sets it, so keep passing
  `-p:EnforceProcessCountAcrossBuilds=false` (harmless otherwise).

## VR game settings and the engine's SystemSettings

- `tools/vr-game-settings.ps1` sets VR-friendly GamerSettings.ini values (VSync, motion blur,
  film grain off, HDR to SDR, 16x anisotropic filtering); `-Restore` puts the user's originals back. On
  LE1 it also does what Halcyon's installer (`MELE-VR.bat`) does: a borderless window (a bordered one is
  capped at the monitor's height, which broke stereo), dynamic shadows off, frame smoothing off, and the
  stereo target, mirrored into `MELEVR.ini`: Halcyon's ladder (`-Quality`, Performance 3072x3188) on the
  first apply or when asked, else `-ResX/-ResY`; a later apply keeps the target. Since 2026-10-23 it is
  the headset's own eye size (2824x2880 on the user's PS VR2: the GPU was over budget at p90 rendering 18%
  more pixels than displayed, research/22). The deploy installs Halcyon's *release* `MELEVR.ini` (its tuned
  code defaults), not the older `src/halcyon/le1/runtime/MELEVR.ini`, which pins stale values.
  **BIOEngine.ini's `[SystemSettings]` wins over GamerSettings'** for `DynamicShadows` and `MotionBlur` (measured
  2026-10-23, research/35), and the game rewrites that file (after every `scale set`; a launch put the defaults
  back once), so **the mod applies the VR values itself** (`game/SystemSettings`, hot-reloaded): `scale set
  DynamicShadows False` on every game (ME1's cost lever; on ME2 and ME3 since the owner's ME2 test of 2026-11-17 night: the
  shadows differed between the eyes, "disable the shadows entirely for both eyes"; there `LightEnvironmentShadows False`
  always too, `engine::adapter::kVrDynamicShadows`, `kVrCharacterShadowsOff`; Setup's sequel path still writes the game's).
  **At their source since 2026-11-29** ([research/62](../../research/62-motion-blur-and-menu-pacing.md) "The shadows at their
  source"): on ME1 `engine/ShadowOptions` pre-hooks `BioGamerProfile.ApplyGraphicsOptions` with the profile's shadow option
  off in a copy, so the game's own re-applies (conversations, cinematics, menus) keep shadows off and the saved profile is
  never changed; on all three games the live switches are read (ME2's and ME3's in `engine/Addresses.hpp` too), and the
  shadow keys are sent after a return only when one reads on. ME3's re-apply (profile option 124) is still corrected after
  the fact; log `shadow options:`,
  `MotionBlur False`, `FoliageDrawRadiusMultiplier 0.5` (and `LightEnvironmentShadows False` while
  the second eye is a replay, sharePass 2/3/5: the right eye drew character shadows where the left eye sees them, research/37
  2026-11-13; **the host says whether it is**, HostServices v43 `secondEyeIsReplay` = `render_levers::SecondEyeIsReplay()`,
  false on a game where sharePass stands down: there the mod puts the player's own `GamerSettings.ini` value back, since
  the game had written our earlier False into `BIOEngine.ini`, except that every game's character shadows are off always
  since 2026-11-18 (`kVrCharacterShadowsOff`; the owner: "shadows permanently disabled" on all three games); a host before v43:
  the file's `sharePass` rule on LE1 only, `engine::adapter::kOlderHostReplaysSecondEye`) through the local player's console
  once a player exists, **again after every level change, each boolean through its opposite first**, and the shadow keys alone
  again after every return to gameplay while the native blur guard skips the full reapply (2026-11-18: cinematics turned them
  back on; gotchas/system-settings-precedence) (research/35
  attempt 49, 2026-10-28: the save's level rendered with the blur although the ini and the title's `scale set` said
  off, and the same `False` there did nothing while True then False turned it off; in stereo the blur's velocity is
  the other eye's view, so every surface smeared its own way in runs of frames: the "assets shift in different
  directions" report); `[SystemSettings]` in `ASI\LE1MEVR.ini` overrides any key (`apply = 0` off); log `system
  settings:`. The tool writes the same three into BIOEngine.ini too. At a heavy spot shadows off and the foliage
  radius took the render thread from 9.35 to 6.88 ms and the GPU from 8.4 to 4.9 (the grass costs per instance,
  twice a frame in stereo; 0.25 pops the grass in too close); motion blur on smeared one eye and not the other
  every few seconds (the blur's "previous frame" is the other eye's view: one shared view state). The engine's
  `show <category>` console toggles attribute a frame's cost by category; `scale set <key> <value>` sets a
  SystemSettings key live (works for those, not for DetailMode or the LOD distance scales).

## LE2: SystemSettings waits for gameplay

**On LE2 `game/SystemSettings` waits until a level has been in gameplay for 3 s**: a `scale set` during the load with the
game's depth of field on faulted the rendering thread in the first gameplay frame, the game hung (9 of 9 runs;
"Defaults from ME1" there, gotchas/me2-scale-set-during-load).
