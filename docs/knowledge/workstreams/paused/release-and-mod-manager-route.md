---
type: Report
title: "Release 0.4.1 prep, then the Nexus / ME3Tweaks Mod Manager route"
description: "Release 0.4.1 and the route to Nexus Mods and ME3Tweaks Mod Manager besides MEVR Setup: what was prepared and what is left."
tags: [paused-work, release, installer, mod-manager]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# Release 0.4.1 prep, then the Nexus / ME3Tweaks Mod Manager route

- Session: release prep / Mod Manager research (local_6e4711d3-c876-45b0-8afe-68637cefc2d4); Written: 2026-11-30

## Goal
The owner: "prepare a new release ... check all of the worktrees which haven't been merged" (version 0.4.1), then "look
into how we could make this releasable for nexus mods and the mass effect mod manager instead of just requiring the
installer, obviously the installer is preferred but we're cut out from other mod audiences" - and, to building it: "Yes,
after 0.4.1".

## State
- **The 0.4.1 release is superseded.** Its commits are on main: bfc32c78 (`project(MEVR VERSION 0.4.1)`, CHANGELOG's
  `## 0.4.1 (2026-11-25)` section). It was held for the Hammerhead fix ("for now delay the release"); meanwhile another
  session landed the Hammerhead work (79967cfa, 8f0c58f0, c17777c9) and released **0.5.0** (6f95f41d, 2026-11-28, "the
  sequels' beta", all three games). No `v0.4.1` tag exists and none should be made now; only `v0.4.0` is tagged locally.
  The 0.4.1 changelog section stays as history below 0.5.0.
- The release worktree `H:/mevr-release` (detached at bfc32c78) no longer exists (cleaned up). Nothing uncommitted from
  this session anywhere; no branch of its own.
- **The Mod Manager / Nexus research is landed:** ab3a24dd, `research/91-mod-manager-and-nexus.md`. Nothing of its
  implementation is built. Nothing installed by this session.
- Worktree audit (done 2026-11-25, verdicts recorded only here): le3-full-save-codec, le3-shared-presentation,
  le2-menu-evidence already on main under other hashes; agent-a2e1 (MoveHold, RefuseGameDraw), left-hand-mode (main has
  GunHand), hand-wip (biotics StepLook), mevr-wt-shadow2's uncommitted GraphicsOptionsGuard superseded by main; agent-a0ed
  TRV2 parked (stopped by the owner 2026-11-21, unbuilt); eleven others had nothing ahead of main.

## Verified
- At bfc32c78: build-mono (LE1-3, `MEVR_HOT_RELOAD=OFF`, voice on) and build-trilogy built; the push review of
  origin/main..main then (224 commits) was clean (no-reply emails only, no binaries, personal paths or decompiler output).
- Packaging at bfc32c78 got past the rig (`dotnet publish` of tools/rig needs `LexDir` pointing at Legendary Explorer's
  nightly under `mod-manager\ME3TweaksModManager\data\ExternalTools\`) and the cockpit placement (needs
  `concept/assets/hull reconstruction/assembled/manifest.json` present in the worktree); the final package run was stopped
  at the owner's hold, so no 0.4.1 zip was produced or Setup-tested.
- research/91's M3 facts come from ME3Tweaks' docs and source (M3 refuses .exe/.dll/.asi in a mod; native code only via
  its curated ASI Manager, which wants public source and a direct GitHub release link; `[CUSTOMDLC]` can carry .pcc). Not
  re-checked against a newer M3 since 2026-11-25.

## Not verified / known problems
- None of research/91 section 4 is built: the ASI still depends on Setup for the menu's RmlUi files and fonts, the Halcyon
  ini, the VR game settings, OpenAL Soft, the voice DLL and model, the body/rig builds and the cockpit package.
- Packaging gotchas worth a row in docs/knowledge/gotchas if they bite again: tools/rig needs `$env:LexDir`; a fresh
  worktree lacks the gitignored/LFS inputs (external/moonshine-voice, llama-cpp, openal-soft, models/voice,
  build/cockpit-hull/BIOG_MEVR_Cockpit.pcc, the hull manifest); submodules in a worktree need
  `git -c protocol.file.allow=always submodule update --init` (or tools/worktree-init.ps1).

## To resume
1. Read `research/91-mod-manager-and-nexus.md` (section 4's seven numbered steps and the Setup-step-to-M3 table) and
   `docs/systems/installer-and-release.md`.
2. Confirm with the owner that the "after 0.4.1" condition now means "after 0.5.0" (0.5.0 is out).
3. Work in a fresh worktree (`tools/worktree-init.ps1`), at most one step per landing, in research/91's order:
   1. embed the menu's RmlUi documents and fonts as resources (the file interface in `menu/MenuUi`; the hard-coded paths at
      MainMenu.cpp:1110/1114, MainMenuSettings.cpp:250/254) with the loose files still preferred when present;
   2. write the Halcyon ini at attach when it is missing (`ini::HalcyonReleaseIni`);
   3. a first-start panel in our menu that applies the VR game settings and offers "Put my game settings back";
   4. "needs the installer" notices where an optional part is absent (OpenAlSoft.cpp:208, SetupRequest.cpp:39-40,
      Calibration.cpp:494, PowerWheel.cpp:148, GalaxyHologram.cpp:312, SquadPlaceDraw.cpp:183) and a dxgi.dll conflict
      warning; install/Detect `ClassifyBink` already accepts LEBinkProxy;
   5. `tools/package-release.ps1` emitting separate per-game ASIs plus a manual zip for Nexus.
   (6, asking ME3Tweaks for an ASI Manager listing, is the owner's; 7, a `DLC_MOD_MEVRCockpit` CUSTOMDLC, optional.)
4. Check each step: build-trilogy and build-mono build, ctest passes, then on the fake headset with the ASI alone in a
   game folder that Setup never touched (a fake/copied install, never the owner's) - the menu opens, Halcyon starts, the
   notices show; `tools\setup\test-fake-game.ps1` still passes (Setup's route unchanged).

## Waiting on the owner
- Start the self-sufficient ASI now that 0.5.0 (not 0.4.1) is out? Yes / wait for a later release.
- Contact ME3Tweaks about an ASI Manager listing (research/91 step 6)? The owner's to do / not yet.
- Ship a Nexus page with the Setup zip plus a manual zip? Yes with the next release / later.
- The cockpit as an M3 `[CUSTOMDLC]` mod? Yes / Setup only.
