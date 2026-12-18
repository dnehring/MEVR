<!-- SPDX-License-Identifier: MIT -->
# Installer and release

MEVR Setup, reports, the shipped defaults and release engineering (the skill release-prep is the procedure). Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Players' installer

- Players' installer ([research/33](../../research/33-installer.md)): `MEVR-Setup.exe` (`tools/setup`, the in-game menu's
  RmlUi glass style; pages Welcome, Install, Optional content, Settings, Repair, Uninstall, Launch) over `src/install`
  (unit-tested): finds the game (Steam, EA app, a picked folder), checks executable compatibility and the OpenXR runtime,
  installs the monolithic ASI, fonts, menu, Halcyon's release `MELEVR.ini` only if missing (then deploy-asi's per-slot
  fixes), the VR game settings, and records it all in `ASI\MEVR-install.json` with backups and key-level ini edits (one
  per line of a repeated key), so Uninstall restores the game exactly. QA fixes (research/33 section 7): Halcyon's
  upstream MELE-VR (`dxgi.dll` marked "MELEVR", `openxr_loader.dll`) is renamed to `*.mevr-off` and put back on
  uninstall; a `bink2w64.dll` another tool put over ours is never touched; the mod's run-time files (`LE1MEVR.ini`, its
  logs) are recorded as user data, so a full uninstall deletes them (and `%LOCALAPPDATA%\MEVR` only when its box is
  ticked); "installed" means the manifest has the mod; a read-only `GamerSettings.ini` is a warning, not a failure. The ASI loader is our own `bink2w64.dll` (`src/loader`, `MEVR-Loader`: 80
  forwarded Bink exports, ME1's 79 and the launcher's `BinkOpenMiles`, the SPI interface, the DRM wait by sampling `.text`;
  ctest `mevr-loader`), unless LEBinkProxy is there; **it goes into `Game\Launcher` too** (research/33 section 12), where
  with `-game 1` it starts Mass Effect 1 with the launcher's arguments and with `-autoterminate` ends the launcher.

- Executable compatibility accepts the established fixed version `2.0.0.48602`. It also accepts the per-game SHA-256
  fingerprint of the reviewed Steam executables when the numeric version fields differ. The fingerprint ignores the PE
  checksum and the four fixed file and product version fields. Setup checks this before install. The host rechecks the
  executable at attach and validates its live address table, rejecting mismatched signatures on the fingerprint path.
  **One click** (the user, 2026-11-05): the Welcome page's Install installs at once with the defaults (Options opens the
  Install page), then the same button is Launch. Launch starts SteamVR first when it is the active runtime (waits up to 60
  s; other runtimes get a line saying what to start), then, on Steam, asks Steam for `-applaunch 1328670 -game 1
  -autoterminate` (`MassEffect1.exe` started directly hands its start back to Steam, which then waits on its "launch with
  these arguments?" dialog: research/33 section 11); the EA app build still starts `MassEffect1.exe` directly [verify].
  `MEVR-Setup.exe --launch` does the same from the command line. Tested on the real game (sections 11, 13): install, verify
  then Repair, uninstall byte for byte, Launch through Steam to gameplay in one click. The game copies its live settings into
  `BIOEngine.ini`'s `[SystemSettings]` during play, so Setup records the VR keys there too (`settings::ApplyEngineSettings`);
  what the mod writes there later (Halcyon's profile resolution, the first VR start's eye size, `DepthOfField`) Uninstall
  puts back too (`settings::ModWrites` from `MELEVR.ini`, `ini::Record`). A game never started (no
  GamerSettings.ini) keeps the chosen settings as `pendingSettings` in the manifest and offers "Start the game once";
  the resolution's default without a known headset size is **Automatic** (`auto`, 2026-11-04, the owner): Performance now,
  the manifest's `eyeSizeAtFirstStart`, and the host's `main_menu::FirstStartEyeSize` sets 0.85 of the headset's eye size
  (FSR, on by default, scales it up; Setup's "Headset" choice is the same 0.85) at the first VR start for the launches after
  it, once (`[Display] eyeSizeSet = 1`; log `first VR start:`);
  Repair applies them once the file exists, puts back what Steam's "verify files" removed (loader, TOC entry) and the
  status lists what it would fix (research/33 section 9). Texture packs: the pack's page
  plus Mass Effect Modder's CLI, never bundled or auto-downloaded (Nexus terms); Mass Effect 1's only (`GameSpec::packs`). The
  voice orders are every game's since 2026-12-05 (`GameSpec::voice`; until then Setup called them unavailable for the
  sequels): each game's mod carries its MEVR-Voice.dll. All three games load the downloaded recognizers, ONNX Runtime, and
  the order model from `%LOCALAPPDATA%\MEVR\voice`. Setup automatically copies verified files from earlier game folders, and the hosts
  can still read those earlier installs. In game, Display > Optional content
  writes `%LOCALAPPDATA%\MEVR\setup.request`; the host's ExitProcess hook starts `ASI\MEVR-Setup.exe --request`.
  **Updates** (2026-12-05, the owner): the window asks GitHub's latest release each time it opens (`MEVR-Setup.ini` `[Update]
  checkOnStart = 1`, the default; 0 leaves only the Welcome page's Check button), on a detached thread that touches only its own
  state (`App::StartCheck`; never the preview or a command-line run), and shows it on the Welcome page's Updates row with
  Download and install (`install/Updates` `Prepare` / `Apply`, the downloaded installer finishing after this one exits). Every
  check that got an answer writes `%LOCALAPPDATA%\MEVR\update-check.json` (`core/UpdateNotice`: checked, latest, page); the
  host's `setup_request::UpdateNoticeText` reads it (every 10 s) and the menu's `update_msg` shows "MEVR x.y.z is out: quit the
  game and open MEVR Setup to update" under the rail's chips and in Diagnostics > About while that release is newer than the
  running build (`update_notice::MenuLine`, the one version comparison `updates::CompareVersions` uses too). The game never
  goes online.
  Test only on a fake game: `tools/setup/test-fake-game.ps1` (`scratch\fakegame`; the unit tests ask
  `detect::SetGameRunningProbeForTests`, never the machine's processes, so another session's game can't refuse their installs); pages offline:
  `MEVR-Setup.exe --preview <folder>`. Release: `tools/package-release.ps1 [-Zip]` into `dist\` (local only; it copies
  the third-party licence texts into `licenses\` and refuses while the ASI links LExSDKv2 unless `-LexSdkPermission`).
  **LExSDKv2 has no licence, so the players' build has none of it, on any game** (LE1 2026-10-26; LE2 and LE3
  2026-11-16, T04, research/34 section 6.4): the release (monolithic) build sets `MEVR_LE1_LESDK=OFF`, `MEVR_LE2_LESDK=OFF`
  and `MEVR_LE3_LESDK=OFF` (CMake; each defaults to `MEVR_HOT_RELOAD`), no game links `LESDK-<game>` and
  `engine/ReflectCheck`'s cross-check compiles out (`MEVR_NO_LESDK`: it logs `reflect: no LExSDKv2 cross-check in this
  build`). Development builds keep it; `package-release.ps1` refuses a build tree whose LE1, LE2 or LE3 ASI links it.
  Never add LExSDKv2 use to a code path a players' build compiles.

## One installer for the three games

- **One installer for the three games** ([research/33](../../research/33-installer.md) section 17, T52, 2026-11-16): the game is
  a parameter (`install/Game.hpp` `GameSpec`; `Layout{root, game}`, `Layout::Paths()`; `MEVR-Setup --for LE2|LE3`, or the
  game whose folder `--game` names); each game has its own `ASI\MEVR-install.json`; the launcher's loader is shared and
  stays until the last game is uninstalled; a sequel's `MELE2VR.ini` next to the exe is never written if one is there.
  **The sequels are not offered** unless `MEVR-Setup.ini` has `[Setup] games = LE1, LE2` and the payload their ASI
  (`tools/package-release.ps1 -Games`, which refuses a sequel linking LExSDKv2). Tested on fake games only
  (`tools/setup/test-fake-game.ps1 -Games LE1,LE2,LE3`; `-Setup <old exe> -Trace <folder>` proves ME1 unchanged between
  two builds). Never add an LE1 path constant (`install::paths`) to a step that should work for every game.
  **Offered since 0.4.0** (the owner, 2026-11-20: ME2 and ME3 as an alpha; `package-release.ps1 -Games LE1,LE2,LE3`, its default
  since 2026-12-17 after 0.5.5 went out with ME1 alone; `publish-release.ps1` refuses a ZIP without the three mods), and our
  launcher loader boots `-game 2` and `3` too (T51). **The moving bodies** (research/33 section 18, `install/Bodies`): Install
  runs `payload\rig\mevr-rig.exe bodies` (tools/rig, self-contained, Legendary Explorer's library) on the player's own game
  files, last and at below-normal priority, puts the packages in CookedPCConsole with TOC entries in the manifest and the
  index and colliders in `%LOCALAPPDATA%\MEVR\rig\<G>`; a failed build only warns. Never ship the built packages.
  **The hands' collision shapes** (research/104 step 1, `install/Bodies` `BuildContact`, 2026-11-30): after the bodies the same
  builder runs `mevr-rig contact fit-all` over `payload\rig\contact\contact-packages-<G>.txt` (tools/rig's lists: package names
  only, a cover of every character mesh) into `%LOCALAPPDATA%\MEVR\rig\<G>\contact-shapes.bin` (written as `.tmp` and moved
  over the old one only when the header says whole; recipe in `contact-setup.json`: the builder and the list; kept when it
  matches). It touches nothing in the game folder; a failure only warns (the hands then stop at the game's own physics bodies
  or bone capsules). About 8 s on ME1, 80 s on ME2, 27 s on ME3 (a mesh over 12 m across, a ship, is skipped); 3, 7 and 8 MB.
  The release script copies the lists to `payload\rig\contact`; tested on a fake game only (`mevr-tests`: the command line,
  the file check, the recipe).
  **The arm shells** (research/106, `install/Bodies` `BuildShells`, 2026-12-03): after the collision shapes the same builder runs
  `mevr-rig shell-all <BioGame> --game <G> --game-root <root> --out ...\shells.build --side both --threads <N>` once (N as the
  collision shapes': half the PC's threads, 2 to 6), both arms: the left (`<mesh>.shell.bin`: the biotic arm drawn on the armour)
  and the right (`<mesh>.right.shell.bin`: the squad wheel's omni-tool watch), and swaps the
  folder into `%LOCALAPPDATA%\MEVR\rig\<G>\shells` only when the run exits 0 and at least one left shell came out (recipe in
  `shells-setup.json`: the builder's dll, and the counts per arm; kept when both match). Optional content's Build cuts them again;
  a bodies rebuild for another reason doesn't. **Apart from the moving bodies since 2026-12-06** (`bodies::BuildShellsIn`): every
  install, update and Repair cuts them when they're missing or from another recipe, whether the bodies were ticked, built or
  failed, and removing the bodies keeps them (0.5.1's fresh installs whose bodies didn't build had none, and the biotic arm drew its
  first overlay). Nothing in the game folder; a failure only warns (the biotic arm keeps its overlay,
  the wheel's light the drawn wrist). Its log `rig\shells-<G>.log`, its bar the builder's `progress` lines
  (one per mesh). Both arms on this PC (the published tool, another game running beside it): ME1 20 s on one thread, 7 s on six;
  ME2 44 s and 13 s (24 s on two); ME3 50 s and 17 s (37 s on two: a 4-core PC's share). Until 2026-12-03 evening it was two runs
  of one thread over the whole texture, 2 min, 3.5 min and 8.5 min (tools/rig/README.md "Arm shells"). The players' builder decodes the normal maps itself
  (`tools/rig/BlockDecode.cs`: Legendary Explorer's decoder needs `CompressionWrappers.dll` and ImageSharp, which `payload\rig`
  doesn't carry); its pixels are Legendary Explorer's exactly on every arm texture of the three games (`MEVR_RIG_DECODE_CHECK=1`,
  2026-12-03), and its shells byte for byte the development build's. Tested on a fake game with the stand-in builder (`mevr-tests`
  TestBodies: built at install, kept, a failed or empty build keeps the earlier shells, kept when the bodies are removed, cut with
  the bodies left out or failing, cut again by Repair; `test-fake-game.ps1` the same on the fake ME1).

## Report a problem

- Report a problem ([research/33](../../research/33-installer.md) section 8): MEVR Setup's page (or `--report [--snapshot]
  [--perf]`), the menu's Advanced > Diagnostics > Report (`plugin/ReportRequest`: starts `ASI\MEVR-Setup.exe --report
  --from-game` at once, background priority, no window) and the crash offer (`install/ReportMarks`) write a redacted
  `MEVR-report-<date-time>.zip` to the Desktop with REPORT.md first (`install/Report`, `install/Zip`; unit-tested). Never
  uploads anything. Issue form: `.github/ISSUE_TEMPLATE/bug.yml`. The build's commit: `tools/cmake/BuildInfo.cmake`.
- **Report a bug** (the menu's top bar, [research/100](../../research/100-in-game-bug-reports.md) section 5, 2026-11-29):
  - the player dictates what happened (`plugin/Voice` dictation, never taken as orders);
  - Save takes a snapshot of the paused game and the 30 s of movement before the menu opened, kept in memory only
    (`plugin/TestLoop` `SaveRecent`, `[Report] recentSeconds`);
  - the zip goes to `%LOCALAPPDATA%\MEVR\reports`, the newest 5 kept, with REPORT.md's "The moment" (the words, the level
    from `mod.map`, the weapon) and `recording/recent.mevrrec`;
  - after the game quits, the setup opens the pre-filled issue page (title and `happened` from the words) and the folder.
    Nothing is posted.
- **Every report from the game carries its last 30 s of frame timing** ([research/123](../../research/123-reports-carry-frame-timing.md),
  2026-12-06): `plugin/RecentFrames` keeps every VR frame (interval, the display period xrWaitFrame handed out, the time in
  xrWaitFrame and xrEndFrame, the submitting thread's own CPU time) and engine tick (interval, engine, the whole hook) in two
  rings, always, in all three hosts (fed by `plugin/PerfProbe`'s wrapped xrWaitFrame/xrEndFrame and the tick hook). At a
  report `plugin/ReportRequest` writes `reports\recent-frames.json` and Setup adds it as `perf/recent-frames.json`;
  `core/vr/RecentFrames`' `Judge` names who set the pace (full rate, the runtime's throttle, the render thread, the game
  thread, or outside the game) in REPORT.md's "Frame rate" section, the issue summary and the inbox's `report.json`
  (`framesPace`, `framesVerdict`). Nothing to switch on; the 20 s frame-breakdown capture (`--perf`) stays for detail.
- **Halcyon's logs are capped** (`src/halcyon/MevrLogRotate.h`): a fresh file each launch, the one before kept as
  `.prev`, and a new file past 32 MB within a launch.

## The owner's dev settings are the shipped defaults

- **The owner's dev settings are the shipped defaults** (2026-11-05, after the first QA pass of the release found the
  release without them): `[Hands] handPitch = 90` (`vr::menu_settings::kHandPitchDefault`: the game's hand model sits 90
  degrees off the grip pose; the menu's hand-angle row trims around it), `[Performance] sharePass = 5`,
  `umbraSecondEyeClearBits = 2`, `[Performance] earlyFrameWait = auto` (the late wait for a streamed Meta headset: a Quest stuck at half rate after every load with the early one, research/22 2026-11-07), `pacingRecovery = auto` (bounded recovery for streamed Meta headsets, off otherwise), `pacingRecoveryTries = 3` per level, `frameLoop = halcyon` (`full` overrides earlyFrameWait for the wait/begin-before-render experiment; research/22), `[Upscale] method = fsr`, `[Game] pauseUnfocused = 0`, the render target at 0.85 of the
  headset's eye size, and in Halcyon's fresh `MELEVR.ini` (`ini::HalcyonReleaseIni`, `tools/deploy-asi.ps1`) `decoupledPitch = 1`,
  `cameraOffsetEnabled = 1` (right 0.078, up -0.082) and `screenDistanceEnabled = 1` (0.674). A new setting the owner tunes in
  their own file is a candidate default: compare `ASI\LE1MEVR.ini` and the active `MELEVR.ini` profile with a fresh install's.
  Since 2026-11-07 the X/grenade defaults are `[Throwables] grenadeButton = 0` and `hands = both`: X selects powers,
  a grip at the left chest (either hand by default since 2026-11-07) takes a physical grenade.

## Release engineering

- Release engineering (docs/release-checklist.md section 5): **the version is written once**, `project(MEVR VERSION x.y.z)`
  in `CMakeLists.txt` (generated `mevr/Version.hpp` for the C++ and the `.rc` files; the binaries' ProductVersion is
  `<version>+<commit>`; the menu's About shows both). `tools/package-release.ps1` refuses a dirty tree (`-AllowDirty`), a
  version or tag other than CMake's, binaries not built from HEAD, check-spdx or ctest failures (`-SkipTests`), and puts the
  PDBs in `dist\MEVR-<version>-symbols` (the binaries name theirs without a path: `/PDBALTPATH`). CI:
  `.github/workflows/build.yml` (windows-2022 for VS 2022; the players' build without LExSDKv2, ctest, check-spdx, check-okf)
  and `release.yml` (a version tag: the package without the cockpit, built and tested on Windows. A separate job runs
  `tools/publish-release.ps1`: the pinned add-ons first, then that tag as latest. Symbols stay in Actions). CI builds only
  the target `mevr-test-programs` before ctest: a test's program goes in it (ctest `mevr-test-programs-listed` names one
  that isn't, `tools/check-test-programs.py`).
- **The add-ons a release pins** (since 0.5.3, `install/Downloads`): the main ZIP's `payload\downloads.json` names every
  optional download by release tag, file, size and SHA-256: `dlss` (the DLSS plugin's own pre-release `dlss-<N>`,
  `MEVR-DLSS.zip`: see "DLSS Super Resolution, a plugin of its own" below), `squadmates` (a content pack's tag, e.g.
  `squadmates-v2`, one ZIP per game), `voiceModel` (e.g. `voice-model-1/model.gguf`). MEVR Setup downloads only those files,
  checked against the pin, with no release listing asked; a malformed file is refused whole. Install and Repair copy it to
  `ASI\downloads.json`, so the game's copy of Setup (Optional content) uses the same pins. A file without a pin (a payload
  from before 0.5.3, a fork) falls back to the lookups of 0.5.2; `[Voice] modelUrl`/`modelSha256` in `MEVR-Setup.ini` win
  over the pin. The install record keeps what was installed: `MEVR-install.json` `addOns` (`dlss`, `squadmates`: id, tag,
  file, SHA-256; 0.5.2-0.5.4's `dlss-runtime` and `dlss-renderer` are dropped at the next DLSS install, repair or update).
  Publishing never replaces or deletes a published add-on: a changed pack is a new tag, so every older release keeps
  downloading exactly what it pinned. `tools/publish-release.ps1` publishes the missing add-ons as pre-releases (the updater
  takes only `releases/latest`), reads every pin back, then `v<version>` (docs/release-checklist.md "Publishing"; ctest
  `mevr-publish-release`).
- **DLSS Super Resolution, a plugin of its own** (since 0.5.5, the owner, 2026-12-13: the code release must not wait on
  DLSS). Every game's ordinary host carries DLSS's paths (`MEVR_STEREO_NGX`, `plugin/DlssLoader.cpp`) and links nothing of
  NVIDIA's; it loads `ASI\ngx\MEVR-DLSS.dll` once, through the C interface `core/d3d11/DlssPluginApi.h` (`MevrDlssGetApi`,
  `MEVR_DLSS_ABI` 1), and logs `DLSS plugin: <its version>` or why not. Without the plugin `dlss::Available()` is false:
  `[Stereo] dlssSr` reads as 0 everywhere (the renderer, the sequels' size limit, the menu) and the menu hides its DLSS rows.
  The plugin (`src/core/d3d11/DlssPlugin.cpp` over `StereoDlss.cpp`, with CheekyFoveatedDLSS's fixed foveation: GPL-3.0 as a
  whole) is built in `build-mono-ngx` by `tools/package-dlss.ps1 -Tag dlss-<N>` into `dist\dlss-<N>\MEVR-DLSS.zip` (the plugin,
  NVIDIA's `nvngx_dlss.dll` v310.9.16, their licences, `DLSS.md`); a `dlss-*` tag runs `.github/workflows/dlss.yml`, which
  publishes it as a pre-release. A code release pins it with `package-release.ps1 -DlssTag` (default the newest, `dlss-1`;
  the package stops if that release isn't published or staged; `-NoDlss` leaves DLSS out). So: a new `dlss-<N>` only when the
  plugin, its interface, NVIDIA's runtime or the foveation changes; push it and let it publish before the `v<version>` tag that
  pins it. A change to `MevrDlssApi` raises `MEVR_DLSS_ABI` and needs a new `dlss-<N>` in the same release (an old plugin is
  refused by ABI, never half-used). MEVR Setup (`install/DlssDownload`) downloads the one ZIP for every game, installs both
  DLLs in `ASI\ngx` (content `dlss`) beside the ordinary host and menu, and moves a 0.5.4 install of the old per-game DLSS
  renderer back to the ordinary host (`FinishDlssSwitch`); `tools/setup/test-dlss-component.py` (CI, the release workflow)
  checks every path with a stand-in archive or `--dlss-zip`. Locally: `tools/play-latest.ps1 -Dlss` builds the plugin and
  copies it and the runtime beside the hosts.
  The build uses SignPath Foundation when the repository has the SignPath variables and token (docs/code-signing.md,
  `.signpath/artifact-configuration.xml`). Every binary's ProductName is "MEVR" (SignPath's rule; Setup finds our loader
  by "MEVR" in it). Setup's icon:
  `assets/icon/mevr.ico` from `tools/make-icon.py`. Player-facing changes go in `CHANGELOG.md`.
