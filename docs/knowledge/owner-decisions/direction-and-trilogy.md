---
type: Decisions
title: The owner's decisions - direction, the trilogy, performance and shipping
description: What the mod is built on, how ME2 and ME3 relate to ME1, the stereo, performance and HDR rules every game must keep, and how the mod reaches players - each with its date, the owner's reason and where it is built.
tags: [decisions, owner, trilogy, renderer, performance, release]
status: living
timestamp: 2026-12-12T22:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-07T02:10:00Z }
---

# How to use this page

These are the owner's decisions, not defaults a session may retune: a change that breaks one needs the owner's new word,
recorded here with its date in the landing that builds it. Where a decision is already written in full elsewhere
([CLAUDE.md](../../../CLAUDE.md), a `docs/systems/` file, a research note), the entry is one line and a link; read the
source before acting. Where the owner was quoted, the words are theirs.

# Direction

- **Our work is VRIK; Halcyon's renderer is the base we build on** (2026-10-08; widened 2026-10-23). The owner: "consider our
  work focused on the VRIK with minimal touches to the core experience unless theirs contains bugs". The rules (no head aim,
  `[MEVR]` markers, compare with upstream first) are in [CLAUDE.md](../../../CLAUDE.md) "The renderers and the host". On
  2026-10-23, after the depth and scale problems, the owner agreed to treat Halcyon as our fork and replace its stereo core
  with a metric mode ("proceed in whichever way allows you to make progress"): that is life-size stereo below.
  - Before changing one of Halcyon's settings or behaviours, ask whether upstream shows the problem too
    (`reference/MassEffect1-VR/release/`, `src/halcyon/le1/vr_config.h` defaults).
  - Never replace or reset Halcyon's ini wholesale: the player's profile slots hold real settings, and every setting is per
    slot. Our menu saves Halcyon's live config through its own `SaveProfile` and never writes a reset over a profile
    (`src/plugin/MainMenuSettings.cpp`, [main-menu.md](../../systems/main-menu.md)); the one supported configuration is
    pinned after each load by `MevrBridge::ModernBaseline` ([renderer.md](../../systems/renderer.md)).

# The trilogy

- **ME2 and ME3 continue ME1** (2026-11-14): "this should really just feel like a continuation of the prior mod, not a
  radically new experience ... Everything should really try to use ME1 as default and only deviate where necessary." Start
  every sequel default and feature from ME1's value and code path; write down each deviation and the game fact that forces
  it. The owner's answers of that day: head aim off ("we will need to fast track the VRIK"), conversations on the 3D cinema
  screen, right stick tilt off (ME1's decoupled pitch), interrupts on the triggers, the Hammerhead with ME1's Mako controls
  and cockpit, ME2 ships after M5 ([le2-continuation-plan.md](../../le2-continuation-plan.md); the work list is now
  [trilogy-plan.md](../../trilogy-plan.md)). Later the same day: **no cover snapping on ME2 either** ("it's not a realistic
  experience. It risks the same problems of our skeleton not matching our players position in space"); ME2's vault is the
  game's double A and must work **with a weapon held**, from where the player stands. Menu rows a sequel lacks stay greyed
  until the owner has seen them; `\` stays the menu key and the both-sticks hold always wins.
- **One approach for the three games** (2026-11-16): "We likely need to unify approaches to ensure consistency among all
  games. We would find that some work would not leverage the prior art in ME1 and it lead to a lot of waste." The mechanics
  (read the ledger row, shared core plus per-game adapter, no game-specific copy) are in [CLAUDE.md](../../../CLAUDE.md) and
  [how to catalog](../how-to-catalog.md). Two refinements:
  - **Behaviour too, not only code** (2026-11-16, on ME3's menu hiding the game): "Ideally I want everything consistent." A
    per-game difference in behaviour needs a reason the game forces. Our menu keeps the game's layers visible under it on
    every game.
  - **Choosing between options** (2026-11-17, the sequels' galaxy maps): "whichever gives us the great approximate experience
    to what we have on me1". When a sequel's native control differs from ME1's, build toward ME1's interaction first (the
    ray, the trigger) and keep the game's own as the fallback.
- **Life-size stereo on every game, a release requirement** (2026-11-16): "It should always be life sized stereo for all
  games." ME1's metric stereo ([research/30](../../../research/30-metric-stereo.md),
  [stereo-and-image.md](../../systems/stereo-and-image.md)) is pinned as the only configuration on ME2 and ME3 too; never plan
  or ship a build on upstream's convergent stereo. Check a renderer change with `tools/stereo-check.py`. The sequels' one-Draw
  path was not made a release requirement the same day.
- **The sequels ship as alphas** (2026-11-16): "Release is in alpha, so we'll be doing more work to get feature parity."
  Thespian mode and first-person conversations are offered as experimental on them, as on ME1.
- **Every release ships the three games** (2026-12-17, after 0.5.5 went out with Mass Effect 1 alone): "we need to release
  all of the games". `tools/package-release.ps1` packages LE1, LE2 and LE3 by default; `tools/publish-release.ps1` refuses
  a ZIP without the three mods (`-AllowMissingGames` only on the owner's word).
- **First-person conversations are release scope on ME2 and ME3** (2026-11-19), off by default, the 3D screen the default:
  [the first-person dialogue rules](../first-person-dialogue/owner-rules.md).
- **Individual power cooldowns on ME2 and ME3, as ME1 has them** (2026-12-02): "It just seems to be much more natural in a
  VR experience to want to do less of the cover shooter and more of that solo fighter style ... I think we may just fully
  adopt the idea of individual cooldowns like Mass Effect 1 has." Each power recharges on its own, its own length; do not
  propose a lengthened-timer or partial-lockout variant again. Built: `[PowerWheel] individualCooldowns = 1` (default on;
  `src/game/PowerWheel.cpp`). The squad keeps the game's shared timer (the owner: individual cooldowns for Shepard only;
  `squadIndividualCooldowns = 0`). [research/107](../../../research/107-individual-power-cooldowns.md),
  [powers.md](../../systems/powers.md).
- **Only a holster grab draws, on every game** (2026-11-16, asked whether the sequels' trigger should draw: "No, none of the
  games should do that."). The trigger and the other buttons never draw a holstered weapon; one shared rule
  (`holsters::AllowGameDraw`, `src/game/Holsters.cpp`, `[Holsters] onlyHolstersDraw`) with a per-game hook.
  [weapons.md](../../systems/weapons.md), [research/19](../../../research/19-body-holsters.md).

# Performance and the picture

- **One-Draw stereo is settled; never offer two full renders** (2026-11-06; 2026-11-25). `[Performance] sharePass = 5` is the
  default; two full renders (`sharePass = 0`) are "much too difficult" even on the owner's high-end PC, and cannot work under
  the CPU throttling. Never propose `sharePass = 0`, not as the answer and not as a diagnostic A/B (the owner was emphatic on
  2026-11-25). An eye difference is diagnosed inside the replay: [research/37](../../../research/37-single-pass-stereo.md),
  `tools/eye-diff.ps1`, snapshots. [performance.md](../../systems/performance.md).
- **On ME2 and ME3, Hybrid stereo, not One-Draw** (2026-12-10): "Let's not worry about one draw for now. I think we'll just go
  all in on our hybrid rendering." One-Draw and the second eye's replay on the sequels (ledger R02-R05,
  [research/129](../../../research/129-one-draw-sequels-plan.md)) are parked, not started; don't propose them. Sequel frame-time
  work goes to Hybrid stereo (`[Stereo] alternateFrameWarp = 5`, the shared `plugin/AlternateEyeController`,
  research/78-afw-trilogy-feasibility): the owner's ME2 PS VR2 findings, the history edge strip, the union window inside a DLSS
  tier, the default-on questions. Why: Hybrid measured well on both (ME3 on a fake PS VR2: missed frames to about 0, 1-2 ms off
  the render thread, GPU saved with DLSS), and One-Draw was a large, risky port. A Hybrid default still needs a measurement
  and the owner's yes. ME1's `sharePass = 5` (above) is unchanged.
- **Performance levers may have a default per game, chosen by measurement** (2026-11-16, on the second eye's
  `[Performance] umbraQueryWait`): "I imagine we'd want to consider second-eye settings per game if they are all so
  different." The one exception to "ME1's value is the default", for performance levers only: measure each game (the skill
  `perf-measurement`), put each game's default in its row of `src/plugin/RenderLeversTable.hpp`, and still get the owner's yes
  before a shipped default changes.
- **Windows HDR on must work; never propose turning it off** (2026-11-29): "that's not going to be an option because other
  players may have HDR enabled in their Windows settings." Handle the HDR or float swap-chain case in the mod. A change near
  swap-chain or HDR handling is checked with `[Colour] hdrDisplay = 0` on the fake headset, and the eyes must differ.
  [gotchas/me2-float-swap-chain](../gotchas/me2-float-swap-chain.md), [gotchas/windows-hdr-desktop](../gotchas/windows-hdr-desktop.md).
  (The game's own HDR output is not used: ME1 and ME2 render SDR and get their picture from ME1's colour pipeline, 2026-11-14.)
- **No runtime tweaks asked of players** (2026-11-07, the Quest stuck at half rate after a load): "we cannot expect the end
  user to disable ASW in meta debug tool or anything like that. We need to handle this case." Frame-rate and pacing fixes live
  in the mod; a user-side tweak (ASW, the Oculus Debug Tool, SteamVR or Link settings) may be named only as a diagnostic.
- **Streamer desktop is a stabilized 16:9 eye-view mirror capturing both eyes and vertical perspective** (2026-12-12, after an
  ME2 Skycar session where `SceneCapture2D` at 90 degrees lost vertical dimension and fell behind the vehicle in third person):
  the owner chose the GPU eye-view mirror ("16:9, yes. If also just a little stabilized as well. Ideally we would better capture
  vertical so that the viewer has a good sense of the entire perspective (not just a single eye FOV)"). Default
  `[Spectator] source = eyes`, `view = full` (full binocular width + smooth cubic vertical extension with 1:1 centre),
  `stabilize = gentle` (horizon roll-leveling + light border-free damping), compositing our quad layers and passing 3D cinema
  screens/menus straight through at full quality with zero third scene render across ME1, ME2 and ME3. `SceneCapture2D` stays
  for console external cameras (`mevr spectator at` / `follow`) and `[Spectator] source = capture`.
  [research/49](../../../research/49-spectator-camera.md), [recording-promo.md](../../recording-promo.md).

# Shipping

- **The owner's dev settings are the shipped defaults** (2026-11-05): [installer-and-release.md](../../systems/installer-and-release.md)
  "The owner's dev settings are the shipped defaults" holds the rule and the diff to run before a release.
- **Players install with MEVR Setup from GitHub Releases, never Mod Manager** (2026-10-23): the owner wanted "a mini app menu
  where it handles the installation for everything". Our own ASI loader (`src/loader`, because LEBinkProxy has no licence),
  an install manifest with backups so uninstall restores the game, a launch button. GitHub Releases is home; a Nexus page may
  point to it. Optional packs (textures) are never bundled or downloaded by the mod: the pack's page plus Mass Effect
  Modder's CLI. Pushing and publishing are the owner's. Everything a developer runs by hand for an install must stay
  reproducible by Setup. [installer-and-release.md](../../systems/installer-and-release.md), the skill `release-prep`.
- **DLSS is an opt-in download in MEVR Setup** (2026-12-05). The owner wanted players to select it per game and install
  it without compiling or copying DLLs. Keep the ordinary package independent of the DLSS payload and keep NGX support
  available for developer play builds (`tools/play-latest.ps1 -Dlss`) and releases. Publish the matching shared runtime
  and per-game renderers through the tagged release workflow. Setup uses the current release's pinned DLSS pre-release
  and verifies the selected assets. [DLSS Setup](../../dlss-setup.md),
  [release engineering](../../systems/installer-and-release.md#release-engineering).
- **MEVR's own loader on all three games** (2026-12-05; ME1 first, ME2 and ME3 the same day after fake-headset runs reached
  gameplay). Why: LEBinkProxy's MinHook snapshots every thread on the PC per hook (about 2 s of stalls at start-up); ours walks
  only the game's threads. A report or install record that still says `loader: lebinkproxy` after this date may be stale:
  check `bink2w64.dll`'s ProductName ("MEVR"). ME3Tweaks Mod Manager may put LEBinkProxy back when it installs mods; if
  start-up stalls return, check that first.

# Citations

- Memories (the owner's notes, kept by the sessions): keep-halcyon-baseline, me2-continues-me1, unify-trilogy-approaches,
  life-size-stereo-every-game, individual-cooldowns-sequels, only-holsters-draw-all-games, one-draw-must-be-fixed,
  perf-settings-per-game, no-windows-hdr-workaround, no-user-runtime-tweaks, dev-settings-are-defaults,
  standalone-installer, me1-own-loader, hybrid-over-one-draw.
- [The parity ledger](../../trilogy-parity-ledger.md), [the trilogy plan](../../trilogy-plan.md),
  [research/107](../../../research/107-individual-power-cooldowns.md), [research/30](../../../research/30-metric-stereo.md),
  [research/37](../../../research/37-single-pass-stereo.md), [research/49](../../../research/49-spectator-camera.md).
