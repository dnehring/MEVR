<!-- SPDX-License-Identifier: MIT -->
# The trilogy plan: one work list, by feature

**As of 2026-11-16, main `f67d10dd`.** This is the work list for MEVR on all three games. It replaces the per-game plans
as the place to pick work from; they stay as the record of how each game got here (each has a banner pointing back).

**Why it exists.** The owner, 2026-11-16: "We likely need to unify approaches to ensure consistency among all games. We
would find that some work would not leverage the prior art in ME1 and it lead to a lot of waste." Until today five plans
and handoffs each decided reuse for themselves, and lanes picked work per game and built it per game. The
[parity ledger](trilogy-parity-ledger.md) counted the result: 12 cells where a sequel has its own copy of something ME1
has (a "fork"), three seam vocabularies, and 33 ME1 systems missing on ME2 and 32 on ME3.

**How to use it.**
1. Read [the rules](#the-rules-once). They are the owner's decisions; nothing below reopens them.
2. Find the feature in [the work list](#the-work-list). Its entry says where the shared code lives, what is left per game,
   the check that closes it, what it waits for and who has it.
3. Read that feature's rows in the [ledger](trilogy-parity-ledger.md) (the ids in brackets) before touching code. The ledger
   holds the state and the evidence; this page holds the work and its order. Where they disagree, the ledger's cell is the
   state and this page is out of date: fix it.
4. Take a feature for every game at once. An entry that leaves a game for later says why.

**Keeping it current.** When a change moves a ledger cell, the lane runs `python tools/parity-ledger.py --write`, rereads
its rows, and edits this page's entry in the same landing: the state line, what is left, who has it. A feature whose every
game reads `done` or `n/a` moves to [Closed](#closed-checks-only). New work that isn't a ledger row gets an entry here
first, then a ledger row.

## The rules, once

Each rule has who decided it, when, and where it was said. "The continuation plan" is
[le2-continuation-plan.md](le2-continuation-plan.md); its section "The owner's answers (2026-11-14)" is cited as
"answer N".

### What the game should be

| # | Rule | Decided | Said in |
|---|---|---|---|
| 1 | **ME2 and ME3 continue ME1.** "This should really just feel like a continuation of the prior mod, not a radically new experience... Everything should really try to use ME1 as default and only deviate where necessary." ME1's systems, settings, defaults and resources (menus, panels, fonts, sounds, haptics) on every game. | the owner, 2026-11-14 | continuation plan "The rule"; [le2-from-le1.md](le2-from-le1.md) section 0; for ME3, [the LE3 plan](le3-port-implementation-plan.md) "Outcome and boundaries" |
| 2 | **Port, don't redesign.** A step that changes behaviour names the game fact that forces it (ME2 reloads thermal clips; ME3's powers are custom actions). | the owner's rule, written 2026-11-14 | continuation plan "The rule" |
| 3 | **One code path.** No per-game copy of a module. See [the architecture contract](#the-architecture-contract). | 2026-11-14; restated by the owner 2026-11-16 | continuation plan "The rule"; LE3 plan "Architecture contract"; ledger "Why it exists" |
| 4 | **No head aim.** The hand aims; the head only looks. VRIK is fast-tracked so nothing needs it. | the owner, 2026-10-08 (ME1) and 2026-11-14 (ME2) | CLAUDE.md "Renderer"; le2-from-le1.md section 0; ROADMAP "Not planned" |
| 5 | **No camera recoil, from the first shot.** It "wasn't popular". The view stays level, the gun kicks in the hand, the firing shakes are off at their source. | the owner, 2026-11-14 | continuation plan M3.1; research/le2-vrik-audit.md "No camera recoil on ME2 either" |
| 6 | **The stick doesn't pitch the view** (ME1's `decoupledPitch`). | the owner, 2026-11-14 | le2-from-le1.md section 0 |
| 7 | **No cover snapping.** "We won't snap to cover for VR, it's not a realistic experience. It risks the same problems of our skeleton not matching our players position in space." Physical crouch and the VR cover rule instead; the game's cover protection is kept. | the owner, 2026-11-14 | answer 7; research/23-cover.md sections 6-7 |
| 8 | **Double A vaults, with weapons held**, from where the player stands. Disabling cover never disables vaults, climbs or mission triggers. A two-handed hold must vault too; vaulting with one hand on the gun is to be weighed ("For VR we may need to allow for vault with two handed, but we may want to consider vaulting with one hand. The controls could get sloppy."): both are measured, the hold is kept until the owner picks. | the owner, 2026-11-14; the two-handed hold 2026-11-16 | answer 7; research/le2-traversal.md; [le2-port-implementation-plan.md](le2-port-implementation-plan.md) "Product decisions"; the owner's answers of 2026-11-16 (the lanes' notes) |
| 9 | **Conversations and cutscenes on ME1's 3D cinema screen by default.** First-person conversations in the world are **release scope on ME2 and ME3** (the owner changed priorities 2026-11-19: "I know they were deferred and I'm changing priorities to make them a part of release"): ME1's own, one module for the sequels (`game/SequelConversationWorld`), experimental and off by default on all three games as on ME1. Thespian mode may use the cinema screen. | the owner, 2026-11-14 and 2026-11-15 (deferred); 2026-11-19 (release scope) | le2-from-le1.md section 0; continuation plan M6; LE3 plan "Outcome and boundaries"; T49 |
| 10 | **Authored seated scenes (shuttle rides) allow no traversal and no combat gestures**, and keep head tracking and the dialogue controls. Decided from the native scene's state; physically seated play in ordinary gameplay keeps movement. | the owner, 2026-11-15 | continuation plan M6; [le2-m6-implementation-guide.md](le2-m6-implementation-guide.md) "Current scope"; LE3 plan |
| 11 | **Interrupts are on the triggers**, as the game has them on a pad (LT Paragon, RT Renegade). Nothing of ours claims a trigger in the conversation mode. | the owner, 2026-11-14 | answer 1; continuation plan M5.2 |
| 12 | **SDR for now; HDR is out of play.** `[Colour] hdrDisplay = -1` on every game; the picture work is the best SDR picture in dark scenes. | the owner, 2026-11-14 | answers 5 and 6; research/le2-hdr.md; research/le2-picture.md |
| 13 | **The Hammerhead gets the Mako's controls and cockpit**, in a pass of its own after ME2's first release. | the owner, 2026-11-14; kept out of the current pass 2026-11-15 | answer 3; M6 guide's opening |
| 14 | **The galaxy map opens over the Normandy's projector, with the CIC around it**, as in ME1. A flat table placed from the head is an intermediate step, not parity. | the owner's correction, 2026-11-15 | [galaxy-projector-handoff.md](galaxy-projector-handoff.md) "Intended result"; LE3 plan "Galaxy" |
| 15 | **Menu rows a game doesn't have yet stay greyed.** "Keep them greyed until I can see them." | the owner, 2026-11-14 | answer 8 |
| 16 | **The stick-click hold first.** `\` stays the menu key; holding both stick clicks always wins and is named first in the controller guide. Nothing depends on a controller's menu or system button. | the owner, 2026-11-14 | answer 8; ROADMAP "Not planned" |
| 17 | **Squad weapons stay on the left trigger, and the trigger is only ever the game's own weapon wheel**, with the left hand open and with both hands on the gun: no drawn menu of ours ("just remove the custom menu and just always default to the classic menu"). The weapon row inside the right-B placement wheel was built and reverted at the owner's request. | the owner, before 2026-11-15; 2026-11-18 | M6 guide B "Preserve the approved interaction"; T45 |
| 18 | **The game stays the authority** for damage, ammo, inventory, cooldowns, resources and plot. VR asks the game to act through its own functions and keeps no writable second copy. A reload is done by hand but the game counts the ammo. | 2026-10-07; 2026-11-13 | [trilogy-design.md](trilogy-design.md) rule 3; le2-port-implementation-plan.md "Product decisions"; LE3 plan rule 5 |
| 19 | **No new player-facing default without the owner's yes.** ME1's value is the default; a lane reports a recommendation instead of flipping one. | the owner, 2026-11-11; the lanes' rules, 2026-11-16 | research/le2-picture.md section 5 |
| 32 | **Everything consistent.** "Ideally I want everything consistent. Me3 I'd prefer other elements stay open if it helps with immersion." A per-game difference in behaviour needs a reason the game forces; our menu treats the game's layers the same on every game, and our own quads stay hidden under it on all three (the owner, 2026-11-16, question 10). | the owner, 2026-11-16 | research/trilogy-seams.md "ME3 as ME1", "One recenter rule" |
| 30 | **Sights on the sequels use ME1's systems for now** ("sight details can use me1's systems for now"): ME1's dot, holo, scope, ADS, assist and convergence, each game's names behind the adapter; per-model optic profiles wait for measured numbers. | the owner, 2026-11-16 | the owner's answers of 2026-11-16; T24 |
| 31 | **The trigger never draws a holstered weapon, on any game** ("trigger draw a holstered weapon? No, none of the games should do that."): only a grab at a holster draws (ME1's `[Holsters] onlyHolstersDraw`). | the owner, 2026-11-16 | the owner's answers of 2026-11-16; T25 |
| 33 | **No authored Shepard in first person.** "it will be strange to ever have Shepard's animation ever take place. This is a rule"; then "my rule about playing Shepard animations while in first person is a general rule." The body the player sees and is does what the player does (head, controllers, the body follower, the stick walk); the game's animation may still tick underneath for its notifies and root motion. The audit and the plan: T55, [research/76](../research/76-no-authored-shepard.md). | the owner, 2026-11-20 night | the scene actions lane (research/75) |

### How the work is done

| # | Rule | Decided | Said in |
|---|---|---|---|
| 20 | **ME2 first, then ME3.** ME2 ships after M5 (engine access, the host's services, VRIK, the menus, the cinema screen and interrupts); the rest follows that release. | the owner, 2026-11-14 | answer 4; continuation plan M7; ROADMAP "Next" |
| 21 | **Parallel sessions**, each lane in its own worktree, coordinated by one session. | the owner, 2026-11-14 | answer 2 |
| 22 | **Scripts, not computer use.** Runs are driven by launch, save, console, test-loop and replay scripts; a check that needs what no script reaches waits for the script. | the owner, 2026-11-14 | continuation plan M1.6 and "Who and when" |
| 23 | **One game run at a time**, across all three games and every session: `tools/le2-halcyon-run/run-lock.ps1`. A game running with the lock free is someone else's. Saves and settings are backed up once at the start of a stretch and restored once at its end. | 2026-11-14; widened to three games 2026-11-15 | continuation plan "Who and when"; LE3 plan "Work packages" |
| 24 | **Prune worktrees when work lands** (`python tools/clean-worktrees.py`), keeping those with unlanded work or private evidence. | the owner, 2026-11-14 | CLAUDE.md "Test loop"; LE3 plan "Parallel execution and landing order" |
| 25 | **ME1 must not change.** A change to code LE1 uses gets a same-pose LE1 check on the fake headset, before and after. | 2026-11-14; the lanes' rules, 2026-11-16 | continuation plan M2.2; research/le2-traversal.md "LE1 unchanged" is the pattern |
| 26 | **Land only after `build-trilogy`, `build`, `build-mono` and ctest pass**, through `tools/land-on-main.py`. The owner pushes. | 2026-11-14 | continuation plan "Who and when" |
| 27 | **Four kinds of evidence, never merged:** understood from the source, built and unit-tested, seen in the game by script, accepted in a headset. A compiled adapter, a dispatched call or a drawn layer is not a working feature. | 2026-10-07; 2026-11-15 | trilogy-design.md rule 7; LE3 plan "Parallel execution and landing order" |
| 28 | **Sources we may use:** our own code, Halcyon's GPL renderers, Overlord (GPL-3.0) for reload and hand ownership. Never a closed binary (the Titanfall VR mods are closed). LExSDKv2 has no licence: no players' build links it. | 2026-11-13; 2026-10-26 | [le2-port-reuse-map.md](le2-port-reuse-map.md); CLAUDE.md "Licensing rules" |
| 29 | **Never `streamlevelin`; never `tools/game-slot.ps1 return` without asking; never change the machine's OpenXR runtime or another game's ini to make a test work.** | 2026-11-09 to 2026-11-15 | LE3 plan rule 6 and "Reuse the save/editor and test flow"; M6 guide |

### The architecture contract

From the LE3 plan's "Architecture contract: implement each feature once" (2026-11-15), which holds for all three games:

1. **Existing boundaries first.** Solvers, gesture machines and view descriptions in `src/core`; native queries and
   commands on the game thread in `src/game` and `src/engine`; rendering and input services in `src/plugin`; small
   versioned host/mod messages. Refactor a per-game conditional into an adapter where a third game shows the need.
2. **Semantic contexts.** Shared code gets "conversation", "galaxy map", "GUI", never a mode number (ME3's
   conversation/cinematic/GUI/movie/galaxy/orbit are 7/8/9/10/11/12; ME2's 5/6/7/8/9/10).
3. **Explicit capabilities.** A service is served only when its renderer part, native adapter, lifecycle and ownership
   exist. `not LE1` must not silently mean ME2, nor `not LE2` mean LE1.
4. **One owner** of the XR session, Present, the ProcessEvent chain, the controller samples and each hand. One physical
   action makes at most one native request. No script call off the game thread.
5. **Native authority.** An adapter says requested, rejected, started, completed or interrupted; a void call is not
   success. Cached objects, pending orders and late speech are bound to the world, player and scene they were made in.
6. **One delivery and testing system.** Three ASIs are normal; one menu, one recogniser, one runner, one save-tool
   interface, one evidence format.

**The ledger's rule** (2026-11-16): build a feature as **the shared core plus a small per-game adapter** for native facts
(addresses, class and field names, game modes), never as another game-specific copy. A copy is a "fork" in the ledger and
is work to remove.

## Lanes on 2026-11-16

Who has what today. "The other session" works outside the coordinating session's lanes: don't touch its files.

| Lane | Takes | Owns | State |
|---|---|---|---|
| U1 | one seam vocabulary and a capability set | `src/halcyon/MevrSeams.h`, the three `mevr_bridge.h`, `plugin/Renderer.hpp` | started |
| U2 | one sequel bridge, one overlay composition | `plugin/HalcyonLe2Bridge`, `HalcyonLe3Bridge`, `HalcyonOverlays`, `OverlayFrame` | after U1 |
| EY | one eye-image pipeline | `plugin/EyeCopy`, `Colour`, `Upscale` | after U1 |
| R2 | ME2's native addresses for ME1's render levers | `engine/Addresses.hpp` LE2 rows, `research/sequel-render-levers.md` (LE2 part) | started |
| R3 | ME3's native addresses for ME1's render levers | `engine/Addresses.hpp` LE3 rows, `research/sequel-render-levers.md` (LE3 part) | started |
| PL | the render levers and the perf probe shared by all three hosts | `plugin/RenderLevers*`, `DrawReplay*`, `PerfProbe*` | started |
| GF | the game-side forks and the audit's small defects | `game/SquadWeapons`, `Le2Squad`, `PowerWheel`, the traversal observers, `ScreenReticle`, `HudPieces`, `SystemSettings` | started |
| C2 | VRIK's rest for both sequels | `game/HandAim`, `ArmIk`, `Weapon`, `Sights`, `Holsters`, the reload, `engine/BonePose`, `core/ik` | resumed |
| PLAN | this page | `docs/trilogy-plan.md`, the banners | this landing |
| the other session | ME3's galaxy projector, then ME2's | `game/Le3Galaxy*`, `plugin/GalaxyHologram`, `plugin/Le3SceneCapture` | running |

## The work list

**State words**, one per game on each entry's State line:

| word | meaning | counts as open |
|---|---|---|
| `done` | nothing left for this game | no |
| `headset` | seen working by script; only a check in a physical headset is left | no (it is in [Headset-only checks](#headset-only-checks)) |
| `verify` | the code is there; a check in the game by script is left (the ledger's **U**) | yes |
| `build` | code is left to write: an adapter, or a shared refactor that must leave the game unchanged | yes |
| `check first` | find out whether the game has the problem before porting anything | yes |
| `later` | deliberately left; the entry says why | no |
| `n/a` | the game lacks the mechanic | no |

**Totals** (counted from the State lines below, 2026-11-17 after lane MEL's T34): 53 features.
Open (verify, build or check first): **LE1 7, LE2 35, LE3 41** (were 8, 36, 41 after the review's fixes; 9, 43, 47 on 2026-11-16).

| game | done | n/a | headset | verify | build | check first | later |
|---|---|---|---|---|---|---|---|
| LE1 | 42 | 2 | 2 | 0 | 7 | 0 | 0 |
| LE2 | 2 | 1 | 11 | 12 | 17 | 6 | 4 |
| LE3 | 1 | 1 | 6 | 15 | 21 | 5 | 4 |

LE1's seven are shared refactors that must leave ME1 unchanged; ME1's own product work is in
[ROADMAP.md](../ROADMAP.md) "Mass Effect 1: released" and mapped under [Shipping](#me1). A sequel's `done` is a feature with nothing left for
that game (T04, engine access without LExSDKv2 on ME2; T11, the engine's settings applied by the mod, on both); everything else seen working by script still
owes a headset check. Ids in brackets are ledger rows (R = renderer table, G = gameplay table) and its numbered Forks.

### Foundations

These unblock the most: almost every other entry gets smaller once they land.

#### T01 One seam vocabulary and renderer capabilities [Seams; Forks 14; R32, R33, R34; G53]
- **State:** LE1 build · LE2 done · LE3 done (audit 2026-11-27)
  Before: LE1 build · LE2 build · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** the sequels' part is done:
  each sequel tree calls 59 of the 66 common seams (ME2 4 seams of its own, ME3 2; the ledger's generated seam table). Left:
  LE1's migration onto `MevrSeams`; R33 and R34 by a grep of the owner's ME2 and ME3 logs.
- **Lives in:** `src/halcyon/MevrSeams.h` (26 functions in six groups: session and frame, view, eye image, composition,
  input and threads, capabilities), implemented once in the host; `RendererCaps` in `plugin/Renderer.hpp`.
- **Left, every game:** each Halcyon tree includes the one header in place of its own `mevr_bridge.h` signatures (they
  differ today in `OnViewBuilt`, `WrapSessionFunctions`, `QueueProcessEvent`, `HudPanelDraw`, `CopyIntoImage`); host
  modules and `BuildServices` ask a capability bit in place of `#if defined(MEVR_WITH_HALCYON_LEx)`. Old names keep
  working as thin aliases while callers move.
- **Closes when:** the generated seam table in the ledger shows one vocabulary; LE1's same-pose snapshots are identical
  before and after; in a run, a key typed in another window toggles nothing on ME2 and ME3 (R33), and LE3's host log
  has no `process event: off the game thread:` (R34).
- **Waits for:** nothing. **Who:** U1.
- **R32, ME3's baseline** (lane FP3, 2026-11-17; research/trilogy-first-person.md section 1): `ApplyMevrBaseline` in le3
  `me2_menu.cpp` after every ini load, ME2's list: first person with the head hidden (rule 1; ME3 started in third person),
  no head aim (rule 4), the stick doesn't pitch the view (rule 6), flat menus and conversations as cinematics on the cinema
  screen, never in the world (ME1's choices, rule 9), no profile hotkeys, no R recenter, the menu key `\` (rule 16). Seen on
  Save 31 (the fake headset); the headset is the checklist's ME3 "First person" line. Lane FX3 (2026-11-17) pinned first
  person in cover too (upstream ME3 went third person there, `CoverThirdPerson`); its check is the combat save's.

#### T02 One sequel bridge, one overlay composition, one menu glue [Forks 1, 2, 13; R20; R17]
- **State:** LE1 build · LE2 done · LE3 done (audit 2026-11-27)
  Before: LE1 build · LE2 build · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** `HalcyonSequelBridge` and
  `SequelOverlays` seen in runs (ME2 `20261116-150654`, ME3 lane U3's Save 31). Left: only LE1's composition; R17 (the
  swapchain cap on ME3) unseen.
- **Lives in:** one `OverlayFrame` (U1). Since lane U2 (2026-11-16): `plugin/HalcyonSequelBridge.cpp` for the seams the
  two sequel bridges repeated (session, frame, view, recenter, controller merge, cinema screen, galaxy settings),
  `plugin/SequelOverlays.cpp` as the one composition for both sequels (capabilities plus each game's adapter,
  `sequel_bridge::game` in `HalcyonLe2Bridge.cpp` / `HalcyonLe3Bridge.cpp`); LE1 still composes in
  `plugin/HalcyonOverlays.cpp`. research/trilogy-seams.md "One sequel bridge", "One overlay composition". Since lane U3
  (2026-11-16, rule 32): ME3's adapter answers like ME2's for our menu, the ring and the traversal cue (three facts gone),
  and one recenter rule holds for all three games ("ME3 as ME1", "One recenter rule").
- **Left, every game:** LE1 onto the shared composition one layer at a time, each with a same-pose pair (the note lists
  the five blocks); LE1's label quad becomes `HudPieceLayers::Interaction` with ME1's default crop; `plugin/MenusLe2`
  renamed `Menus` and called by LE1's bridge too; one `PlacePanel` (ME2's renderer takes `panelsInRoom`). (ME3's merged
  bridge ran with a save loaded on 2026-11-16, lane U3: Save 31, replayed hands, a recenter, our menu; "Lane U3's checks".)
  `plugin/HandReticle` no longer falls back to the controller's aim on a stale aim ray, all three games (dd8e0ca8; same note, "Found").
- **Closes when:** LE1 same-pose snapshots show the same layers at the same places; an LE2 and an LE3 snapshot set shows
  every layer the old compositions drew; an LE3 run with `[Debug] swapchainCap = N` refuses and recovers as LE1's did on
  2026-11-06 (R17).
- **Waits for:** T01. **Who:** U2; U3 (the ME3-only facts, the recenter rule).

#### T03 One eye-image pipeline: colour, tonemap, FSR, the HDR display answer [Forks 7, 8; R13, R14, R15, R16]
- **State:** LE1 V (same pose identical) · LE2 V (colour, FSR) · LE3 V colour, FSR U (2026-11-16, lane EY: research/27
  section 9)
- **Lives in:** `core/vr/Colour`, `core/vr/Upscale`, `plugin/Colour`, `plugin/Upscale`, `plugin/EyeCopy`,
  `plugin/HdrDisplayPolicy`, seam `MevrSeams::EyeImageSize`. One colour, tonemap and FSR core and one display-answer
  policy in all three hosts; the sequels reach them from `EyeCopy` (`CopyIntoImage`), LE1 from its blit's own
  `EyeColour*`/`EyeUpscale` seams (one core, two call shapes: research/27 9.3).
- **Left:** **ME3:** FSR seen in a run with a backbuffer below the recommended eye (the preview's 3072x1728 is wider);
  its HUD panel's colour once the panel is on. **LE1:** its FSR path in a run whose render is below the eye (the fake
  headset's eye is smaller than LE1's render); optional, its blit onto `CopyIntoImage` with a fill argument after a
  same-pose check of its four blit paths. **The sequels:** the render-size and Performance rows (greyed until the owner
  has seen them). **The owner:** the picture defaults for dark scenes (research/27 9.6).
- **Closes when:** LE1's eye snapshots are unchanged (they are, neutral and Quest); an ME2 and an ME3 colour-profile
  snapshot A/B shows the profile applied (both: within one 8-bit step of the CPU reference); an eye rendered below the
  headset's size comes out FSR-scaled on each sequel (ME2 yes, ME3 left); ctest `mevr-eye-copy-warp`, `mevr-colour-shader`
  and `mevr-upscale-shader` pass on the one stage (they do: the WARP test runs the real FSR passes).
- **Waits for:** T01. **Who:** EY.

#### T04 Engine access on our reflection layer; no LExSDKv2 in a players' build [G52, G50, G55; G02's fallback]
- **State:** LE1 done · LE2 done · LE3 done (probably) (audit 2026-11-27)
  Before: LE1 done · LE2 done · LE3 verify
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** the owner's ME3 headset
  sessions of 2026-11-26 (research/57 section 10's logs) came after Setup's install of the players' monolithic build
  (2026-11-22); whether a development deploy came in between is unknown, so confirm `reflect: no LExSDKv2 cross-check in this
  build` in that log.
- **Lives in:** `src/ue3`, `engine/GameAdapter.hpp`, `engine/Addresses.hpp`, `engine/ReflectCheck`. How it was done and
  how to check a build: research/34 section 6.4.
- **Done 2026-11-16 (seen in the game: ME2 development `reflect: 637 of 637`, ME2 monolithic to gameplay with `reflect:
  no LExSDKv2 cross-check in this build`, ME3's engine probe `621 of 621`; research/34 section 6.4):** no module reads through `engine::legacy` on any game
  (HeadTracking, HandAim, ConsoleRequest, Reflections, `engine::World`, Mod.cpp's gate; `engine/Legacy` is the LE2
  diagnostic host's only); `MEVR_LE2_LESDK` / `MEVR_LE3_LESDK` (default = `MEVR_HOT_RELOAD`), so a monolithic build of
  all three games configures without the LExSDKv2 submodule and its ASIs hold none of it; `tools/package-release.ps1`
  refuses a tree whose LE1, LE2 or LE3 ASI links it; `game/CallTrace` runs on every game; ME3's `Engine.Actor.Velocity`
  handle is declared (`game/BodyFollow`).
- **Left, ME3:** a monolithic ME3 build run to gameplay, and its head tracking on the layer in a renderer run.
  **Both:** `kModulesOnLayer` stays false on both: the 10 `ready` modules left
  are ME1 features on ME1's names and addresses (BodyBounds, CoverAcquire, VoicePlace, SoundPlace, AuthoredMoment,
  ConversationFlow, ConversationWorld, GalaxyDump, GalaxyMap, SquadAck); each moves to `kEveryGame` and `Up()` with its
  own feature's entry, not here.
- **Closes when:** a monolithic LE2 and LE3 build links no `LESDK-LEx` and logs `reflect: no LExSDKv2 cross-check in this
  build`; the development builds still log `reflect: N of N checks agree`; the generated module table has no "LExSDKv2"
  note left.
- **Waits for:** nothing. **Who:** nobody (T04's lane ended 2026-11-16).

#### T05 One test runner and one save-tool interface [Forks 10; G54; R25]
- **State:** LE1 build · LE2 build · LE3 build
- **Lane BETA6 (2026-11-27):** `lazarus-fixture.py --state 82` (the medi-gel station in 250ControlRoom: Wilson's conversation, the pickup, then LS85 the game's way; a later state's fixture must not skip the states that build the squad). No pre-Veetor fixture yet (T15): Freedom's Progress past the spaceport was not reached.
- **Lane BETA5 (2026-11-27):** `finish.ps1` ends a sequel stretch from a finally (the stop asked again, the restore always run, every failure named); `tools/le2-save.py` edits the streaming levels' flags; `tools/le2-halcyon-run/lazarus-fixture.py` (Lazarus at a level state); `mevr stream chunks|touch|hold|drop` on the sequels.
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** "the ME3 combat fixture
  blocks every verify" no longer holds: a combat fixture by console exists since dce2ef68
  (`tools/le2-halcyon-run/me3-combat.ps1`, research/le3-combat-fixtures.md "A combat fixture by console"), and a fight
  quicksave (research/88). The runner and the save tools are still forked.
- **Lives in:** today `tools/fake-headset-session.ps1` (LE1), `tools/le2-halcyon-run` (ME2, with an ME3 mode),
  `tools/qa-le2` and the diagnostic LE2 host (`MEVR_LE2_DIAGNOSTIC`), three launchers, and two save contracts
  (`tools/le1-save.py` rewinds; `tools/le2-save.py` recipes and receipts, which `le3-save.py` imports).
- **Left:** one runner with a `-Game` parameter over the one lock; one save-tool interface that does both rewind and
  recipe; the diagnostic host retired once the Halcyon host covers its observers. Two LE1 defects the ME2 notes found and
  nobody fixed: `fake-headset-session.ps1` deploys before it backs up, and `console.request` names no game, so a file
  meant for one game can be consumed by another (le2-from-le1.md sections 3.3, 3.5 and 5). **ME3:** an accepted combat
  fixture (the six existing saves have none: research/le3-combat-fixtures.md), then companion, ladder/vault, melee and
  conversation checkpoints; save rewinds beyond resource edits. **ME2:** a pre-Veetor save for the interrupts (T15), a
  reachable Normandy fixture for the galaxy (T42).
- **Closes when:** the same command with `-Game LE1|LE2|LE3` backs up, launches, loads a save by script, runs a script,
  restores with zero differences and releases the lock; a console request for the wrong game is refused by name.
- **Waits for:** nothing; the ME3 combat fixture blocks every `verify` in ME3's combat entries (T22-T26, T34, T44-T46).
  **Who:** nobody yet.

### Renderer and performance

#### T06 Stereo: two passes and per-eye pose history [R01, R27]
- **State:** LE1 done · LE2 headset · LE3 headset
- **Lives in:** upstream's SFR in `src/halcyon/le2` and `le3` (`calcview_hook.cpp`), `core/vr/StereoPoseTag.hpp`,
  `core/vr/EyePublication`.
- **Left:** physical fusion in a headset on both sequels. The checklist had no ME3 line until this plan added one.
- **Waits for:** the owner's headset. **Who:** nobody (headset).

#### T07 The perf probe on every host [R26]
- **State:** LE1 done · LE2 done · LE3 done (audit 2026-11-27)
  Before: LE1 build · LE2 build · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** the probe runs on both
  sequels with the Present seams (`MevrSeams::PerfPresentScope`): research/sequel-render-levers.md "Results", research/49's
  numbers of 2026-11-23.
- **Lane BETA11 (2026-11-28, [research/94](../research/94-sequel-performance-pass.md)):** about 175 probe captures and 10 render-thread
  samples at 8 heavy places (ME2 Lazarus x3, Freedom's Progress, the Normandy; ME3 the CIC, Firebase Dagger, Earth's prologue),
  the limiting thread named in each (the render thread everywhere); `xrWaitFrame`'s wall time is in the sequels' captures.
- **Lives in:** `plugin/PerfProbe`, `core/vr/FrameProbe`, `tools/perf-probe.ps1` and `.py`.
- **Left:** `PerfProbe` includes Halcyon LE1 headers: split those out (the LE1 part of the work). **ME2, ME3:** the
  seams at each renderer's Present, `xrWaitFrame` and `xrBeginFrame`.
- **Closes when:** `tools/perf-probe.ps1` produces frames, ticks and a probe JSON on each game and `perf-probe.py` names
  the limiting thread; on ME3, mirror cadence 1 against 8 on one fixture (me3-overall-goal-handoff.md section 4).
- **Waits for:** nothing (T01 makes the seams one declaration). Every performance entry below is unmeasurable on the
  sequels without it. **Who:** PL.

#### T08 The render levers: one-Draw stereo, the replay, Umbra, kept shader states [R02, R03, R04, R05, R07, R08, R09]
- **State:** LE1 done · LE2 build (one-Draw) · LE3 build (one-Draw) (audit 2026-11-27)
  Before: LE1 done · LE2 build · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** `keepBoundShaderStates`
  seen on both (ME2 161 kept, about 0.4 ms; ME3 436, about 0.8 ms), the second-eye defaults seen (`umbraShareResults=1` on
  both, ME2's `sfrReplayRetry=0`). Left: one-Draw (`sharePassVerified` is never set for LE2 or LE3,
  `plugin/RenderLeversTable.hpp`), the replay, R04 and R05; the "Left" line's first step is done.
- **The owner, 2026-12-10:** one-Draw and the replay (R02-R05) are parked on ME2 and ME3: "go all in on our hybrid
  rendering" (Hybrid stereo, research/78-afw-trilogy-feasibility; research/129 is the parked one-Draw plan). The sequels'
  frame-time work goes to the Hybrid; the Umbra and shader-state rows below still count.
- **Lives in:** `plugin/RenderLevers`, `plugin/DrawReplay`, `core/vr/ScreenMatrix`, `core/d3d11/ShaderReflect`. The
  recorder and replay are already game-independent; what is per game is an address table and a seam.
- **Left, ME2 and ME3:** first `keepBoundShaderStates` (R08: the cheapest win, about 5 ms cold on LE1; sample the sequel's
  render thread for `CreateInputLayout` first with `tools/sample-render-thread.ps1`). Then one-Draw (R02: the render
  entry, finish, tail start and deleter addresses, the views field and clone stride, a `RecordPass1View` in the SFR
  branch, a skip of the second Draw) with the replay's `Record*` seams (R03). Then find out whether the sequels run Umbra
  at all (R07) before `umbraEyeMatrix`, `umbraQueryWait` and `minScreenRadiusPx` (R09), and whether their shaders take
  `ScreenToShadowMatrix`/`ScreenToWorld` (R04).
- **The second eye (2026-11-16, lanes SP and SP2):** the second eye's 4-5 ms is Umbra's results read spinning for
  queries that are never ready; on a quiet machine after life-size stereo the recommendation is ME2
  `umbraShareResults=1` with `sfrReplayRetry=0`, ME3 `umbraShareResults=1` (render work 11.0 -> 5.8 and 11.5 -> 4.8 ms,
  the second eye still occluded, the pictures today's) (research/sequel-render-levers.md "The batch before the headset
  test"); **the defaults since 2026-11-17** (the owner's yes; lane DEF: per-game `umbraShareResultsDefault` and
  `sfrReplayRetryDefault` in each `kLayout`, an ini's `[Performance]` key still wins). One-Draw stays "not now".
- **The heavy places (lane BETA11, 2026-11-28; [research/94](../research/94-sequel-performance-pass.md)):** each lever A/B at
  the heaviest place per game (ME2 Lazarus's catwalk, ME3 Earth's prologue and Firebase Dagger): the visibility step is 64-81%
  of each eye's render on both, most of it waits for GPU results the late frame wait leaves unrun (T10's `earlyFrameWait = 1`
  halves the render thread everywhere, Earth 31.6 -> 7.3 ms); `umbraShareResults = 0` would cost 7-12 ms, `umbraQueryWait` and
  `ue3QueryWait` = 0 trade the waits for 25-45% more draws, `DynamicShadows`, ambient occlusion and grass move 0.1-0.3 ms.
  ME3's "10.7 ms" is the CIC's galaxy-map side: 3,700 draws an eye at about 1 us plus 3.8 ms of visibility; only one-Draw
  halves the draws (still "not now"; with the early wait the CIC's heavy half has headroom on this CPU).
- **One-Draw's plan (2026-12-10, the owner's ask; nothing built):** [research/129](../research/129-one-draw-sequels-plan.md):
  the steps with a gate each (price it first by skipping the second Draw; the seams; the table; the first frames; the picture
  by class; timing three ways on the fake and the real PS VR2), a "Stereo rendering" menu row (Two renders / Hybrid / Single
  pass, off by default), the eight weak points with the measure for each (the pass-0 capture, shadows in the replayed eye,
  what only the second eye sees, screen-space work, the shared view state, the recorder's cost, captures and DLSS,
  stability), and three questions for the owner.
- **Hybrid stereo on ME3 (2026-12-10, the owner's ask after trying it on ME2):** ME2's controller moved into the host
  (`plugin/AlternateEyeController`) and ME3's renderer got ME2's seams ([research/78-afw-trilogy-feasibility section
  10](../research/78-afw-trilogy-feasibility.md#10-as-built-on-me3-2026-12-10)); the menu's Hybrid row shows on ME3, off by
  default. ME1's stays a plan (section 8.2). First run (section 10.1, fake PS VR2, Firebase Dagger): 98.6% of frames warped;
  missed frames 13.6% with it off, none with it on; render work 7.41 to 5.73 ms. Left: the owner's headset.
- **The owner's PS VR2 findings on ME2's Hybrid (2026-12-10, research/78 "Open on mode 5"):** the effects' depth per eye
  (f51d0e56) and the Hybrid kept under our menu (b42ed507, fpsVR's spikes) are fixed in shared host code, so ME3 has them
  too, but they are measured on ME2 only. The one-frame texture tiles against tall buildings are open.
- **Closes when:** an A/B under a replayed head at one heavy fixture per game (`tools/measure-levers.ps1`) shows each
  lever's cost and a correct second eye (`tools/eye-diff.ps1`).
- **Waits for:** T07 to measure; R2 and R3 for the addresses. **Who:** R2 and R3 (addresses), PL (the shared module and
  the measuring).

#### T09 Life-size stereo and each eye's own frustum [R23, R06]
- **State:** LE1 done · LE2 headset · LE3 headset (both seen working by script on the fake headset, research/30 9.3)
- **Lives in:** `plugin/MetricStereo`, `core/vr/MetricStereo` (all three hosts since 2026-11-16, lane LS); the common seams
  `PlanStereo`, `NoteStereoSubmit`, `LifeSizeStereo` (`src/halcyon/MevrSeams.h`); render-side LE1's render_hook.cpp
  (`ApplyMetricEyeOffset`, `ApplyMetricFrustumSEH`), the sequels' one header `src/halcyon/MevrMetricView.h`; per-game
  facts in each tree's `MevrPlanStereo` (me2_xr.cpp) and the baselines (le2 `ApplyMevrBaseline`, le3 `LoadValues`).
- **Done (research/30 section 9):** upstream on the sequels read, modelled and measured (ME2 -0.9 degrees per eye
  divergent, as ME1's upstream; ME3's crossed shift put infinity near 1.2 m); both sequels now render each pass from its
  eye's real place at 100 uu per metre, no convergence, the lean from the eyes' centre at 1:1 forward, each eye through
  its own frustum in a window widened to hold both eyes (ME1's), pinned as their only configuration (`[MEVR-STEREO]`
  lines; `stereo.measure` or `[Debug] upstreamStereo = 1` brings upstream back for a measurement). ME2 measured +2 to
  +7 px on far scenery, the HUD panel unchanged; ME3 +0.66 degrees per eye in a 2.8 m room (expected 0.65), in mode 1
  while its game UI is still in the eyes (mode 2 follows once ME3's HUD panel takes the UI).
- **Done after the review (lane FXR, 2026-11-17, research/30 9.4):** no pass renders upstream's stereo any more (the
  latch takes the last stereo plan or the eyes' centre, never mode 0; the cinema screen's last pair routed as rendered; a
  frame shown flat expires the plan), a view whose CPU window can't hold the eyes renders on the symmetric window,
  `umbraEyeMatrix` and ME3's command gate guarded on the render thread (the gate a table row), tests for all of it; the
  PS VR2's eyes replayed on both sequels: ME2 parallel, nothing missing at the outer edges, LE1 unchanged at the same pose.
- **ME3 on the shared symmetric window (2026-11-17, the owner's answer to question 12; lane DEF):** mode 1 by default
  (`MELE3VR.ini [VR] MetricEyeFrustum = 0`, LE1's `sfr2MetricEyeFrustum`; not pinned by the baseline), so each lamp's flare
  sits on its lamp in both eyes; still life-size (both seen with the PS VR2's eyes replayed, research/30 9.5). ME1 and ME2
  keep mode 2. The cost is sharpness: each eye's crop of the window at the backbuffer's 16:9 has 24% fewer pixels per
  degree across and 36% fewer down than mode 2 (a render size with the window's own shape would give the vertical back).
- **ME3's flare path found and fixed, the window's shape and size measured (lane FL, 2026-11-17,
  research/le3-flares-and-window.md; all off by default, question 17):** the reflection pass (`0x26B780`) projects through
  `+0x260` and unprojects through `+0x210`, which `[INVMAT]` makes the eye's in mode 2; `plugin/FlareWindow` (ME3's host
  only, `[Stereo] flareWindow = 1`) gives that one call the window's own inverse: in mode 2 the flares sit on their lamps
  in both eyes, at no measurable cost (ME2's pass unprojects through `+0x2E0` and is right; ME1 has no UE3 lens flare). The
  sequels' fill window takes upstream's side-by-side half-eye aspect and stands 1.56x taller than the eyes:
  `[Stereo] windowEyes = 1` (both trees) takes their union. ME3 renders any size whose sides are multiples of 8 (3072x2216
  and 4056x1728 seen; 4054 fell flat: `0x36CDC0` rounds the scene targets up). Per eye, px/deg across x down with the
  PS VR2's eyes: today 14.6 x 7.3; the eyes' window 14.6 x 11.3; mode 2 + the fix 19.2 x 11.3; 3072x2216 in mode 1
  14.6 x 14.6, in mode 2 19.2 x 14.6. Life-size in every variant (`stereo-check.py`, the same nine directions).
- **ME3 back on mode 2 at 3072x2216 (the owner's answer to question 17, 2026-11-17; lane DEF2):** `MetricEyeFrustum = 1`,
  `flareWindow = 1` and `RenderW/RenderH` 3072x2216 are ME3's defaults (code, `src/halcyon/le3/runtime/MELE3VR.ini` which the
  deploy and Setup install, `vr-game-settings.ps1 -Game LE3`, the runner); `windowEyes` stays off. Save 31 with the PS VR2's
  eyes: `[MEVR-STEREO] stereo mode 2`, each eye 19.2 x 14.6 px/deg from a 3072x2216 target, the flares on their lamps in both
  eyes (left -25 px, the streak's own asymmetry; right +5 px; with `flareWindow = 0` off the lamp again), `stereo-check.py`
  +0.69 to +1.29 degrees per eye crossed at FL's nine directions, as before. **Found:** with the aspect window and the taller
  render, the CPU (culling) window is +-1.8418 x +-2.6571, twice the eyes' height (the fill takes the backbuffer's half-width
  aspect, now 1536/2216): question 17 (b)'s `windowEyes` brings it to the eyes'; its cost at 3072x2216 is unmeasured.
- **Left:** a headset look at a lamp-lit room on ME3; `windowEyes` after a HUD check (question 17 (b)); `[DISTFIX]` in mode 2
  unmeasured (no scene with distortion yet); the owner's headset check (depth, size, comfort, nothing popping at an
  eye's outer edge); the wider culling window's cost (lane SP's levers).
- **Closes when:** `stereo-check.py` reads parallel far scenery and a pistol at 0.5 m reads 0.5 m on each sequel, and the
  owner's headset check (notes/headset-checklist.md section 8).
- **Waits for:** the owner's headset; question 17 (b), the eyes' window. **Who:** lane LS (2026-11-16); ME3's flares and
  window, lane FL (2026-11-17); ME3's defaults, lane DEF2 (2026-11-17).

#### T10 Frame pacing for streamed headsets [R24]
- **State:** LE1 done · LE2 headset (built 2026-11-27) · LE3 headset (built 2026-11-27)
- **Lane BETA3 (2026-11-27):** inert on ME2's fake headset (`quest pacing: pacingRecovery=auto effectiveActions=0`, `eligible:false`, nothing entered).
- **The early wait A/B (lane BETA11, 2026-11-28; [research/94](../research/94-sequel-performance-pass.md)):** on SteamVR's null
  driver (a headset that isn't a streamed Meta one; 30 fps, the GPU at P3 all day) `earlyFrameWait = 1` halves both sequels'
  render thread at every heavy place: ME2 Lazarus 9.8 -> 5.2 ms, Freedom's Progress 8.0 -> 3.8; ME3 CIC 6.4 -> 3.4, Dagger
  9.9 -> 5.1, Earth 31.6 -> 7.3; frames over 11.1 ms 25-100% -> 0-1%, p99 35-39 -> 7-11 ms. With the late wait the GPU runs a
  frame a whole runtime period after the CPU issued it (31 ms at the first eye, 3 with the early wait), so the next frame's
  occlusion reads spin. **ME1's auto on the sequels since 2026-11-28** (the owner's answer to question 21:
  `plugin/HalcyonSequelBridge.cpp` `EarlyFrameWait(true)`); a streamed Quest keeps the late wait until the Quest run.
- **Lives in:** `plugin/QuestPacing` (one module, three hosts) and `core/vr/QuestPacing`; LE1's seams
  `MevrBridge::EarlyFrameWait`, `FullFrameLoop`, `QuestPacing*`, the sequels' `MevrSeams` group 7 of the same names (called in
  each `RunFrame`, `src/halcyon/le2/me2_xr.cpp` and `le3/me2_xr.cpp`; the world's identity from each engine probe's
  `ReadWorldIdentitySEH`). research/22 "Frame pacing on the sequels".
- **Done (lane BETA2, 2026-11-27; built and unit-tested, not run):** ME1's defaults: `pacingRecovery = auto` (the refresh
  requests only for a streamed Meta headset), `pacingRecoveryTries = 3`, `frameLoop = halcyon`; `earlyFrameWait = auto` keeps
  each sequel's late wait for every headset (ME1's auto for a streamed Meta headset; for the others ME1 waits early: the
  owner's question below). Upstream's display lock at one period stands down for a frame the early wait or the full loop
  already waited for; its half rate holds and counts as capped. On a headset that isn't a streamed Meta one nothing changes
  (new log lines only). ME1's compiled code compared before and after (research/22).
- **Left:** the owner's Quest over Link and Virtual Desktop after loads on each sequel (fpsVR; notes/headset-checklist.md
  section 8); ~~an A/B of the early wait on the sequels before the owner decides it for headsets that aren't streamed Meta
  ones~~ done (lane BETA11, above): the owner's question 21.
- **Closes when:** a streamed Quest holds full rate after a load on each sequel (a headset check; the null driver can't
  show it).
- **Waits for:** the owner's headset. **Who:** lane BETA2 (the port).

#### T11 The engine's settings, applied by the mod [R11, R12]
- **State:** LE1 done · LE2 done · LE3 done (2026-11-16, lane SP2: the close condition below met)
- **Lives in:** `game/SystemSettings` (`scale set` after each level change, each boolean through its opposite).
- **Left:** ~~gate `LightEnvironmentShadows False` on the host's replay~~ done 2026-11-16 (GF2, HostServices v43
  `secondEyeIsReplay`; elsewhere the player's own value). On ME2 the key alone changed nothing visible at Freedom's
  Progress; the ground shadows there are `DynamicShadows`, which ME1's value keeps off on every game: the owner's
  answer of 2026-11-16 evening ("The second eye and dynamic shadows"). ~~Lane SP measures each second-eye option per
  game with and without them~~ done (lane SP2, research/sequel-render-levers.md "The batch before the headset test"):
  with each recommended option the shadows are right in both eyes on both sequels (Miranda's and her gun's at Freedom's
  Progress, Shepard's on the Normandy), about 0.4 ms; **on on ME2 and ME3 since 2026-11-17** (the owner's yes, lane DEF:
  `engine::adapter::kVrDynamicShadows`; off on ME1, its cost lever). ~~ME3: no receipt yet that `scale
  set` applies at all~~: it does (the log's `system settings: scale set DynamicShadows True ...` and the frame changes in
  both eyes). Still unshown on ME3: `MotionBlur` and `FoliageDrawRadiusMultiplier` (the ledger's R12).
- **Closes when:** an ME2 and an ME3 snapshot show character shadows; ME3's log has the `system settings:` lines and an
  A/B of `DynamicShadows` changes the frame. Met on both (stretches `LE2-20261116-201015`, `LE3-20261116-202316`).
- **Waits for:** nothing; once T08 brings the replay to a sequel the gate follows the capability. **Who:** GF.

#### T12 The motion-blur guard [R10]
- **State:** LE1 done · LE2 done (fake headset; the headset left) · LE3 verify (audit 2026-11-27)
  Before: LE1 done · LE2 verify · LE3 verify
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME2's five pairs seen
  (Save 4); ME3's seven seen at the recenter, other scenes unseen (ledger R10).
- **Lives in:** `plugin/MotionBlurGuard`, with a per-game proxy-pair table in `engine/Addresses.hpp`.
- **Done, ME2 (lane AU6, 2026-11-18, d9ba2593):** five audited proxy pairs, installed and healthy on Save 4 (81 conversions in
  40 s, 0 unknown), the menu-return reapply standing down (research/le2-motion-blur-guard.md). **Left:** the headset (no
  one-eye smear on a fast turn); **ME3:** seven proxy pairs guard the recenter; other scenes and the stale-copy case are
  open (research/le3-recenter-transition-failure.md).
- **Waits for:** nothing. **Who:** nobody yet.

#### T13 Recenter, and the tilted start removed [R28]
- **State:** LE1 done · LE2 verify · LE3 verify (audit 2026-11-27)
  Before: LE1 done · LE2 build · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** both sequels call
  `RecenterOrientation` (le2 and le3 `me2_xr.cpp`, 036d544b; ledger R28): the "never call" above no longer holds. The
  yaw-only path was seen; the tilt correction never triggered (the fake headset gives no tilted base: a replay that feeds one
  closes it). The controller's recenter: T43.
- **Lives in:** `core/vr/Recenter`, `plugin/RecenterTilt`, seam `RecenterOrientation`.
- **Left, ME2 and ME3:** both recenter yaw-only and never call `RecenterOrientation`, so SteamVR's upside-down start
  reaches them (`RendererLe2::RecenterTiltDeg` answers 60 and nothing reads it).
- **Closes when:** a replayed tilted base space is levelled by a recenter on each sequel (`[MEVR-RECENTER]` in the log).
- **Waits for:** T01 (the seam is in its view group). **Who:** U1 brings the seam; the call in each sequel has nobody yet.

#### T14 The HUD panel, the hand reticle, the game's crosshair hidden [R18, R19]
- **State:** LE1 done · LE2 headset · LE3 verify
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME3's HUD panel seen (Save
  31); the hidden crosshair and the combat HUD are unseen though the combat fixture exists (`me3-combat.ps1`): they no longer
  wait for the owner's combat save.
- **Lives in:** `plugin/HudPanel`, `plugin/HandReticle`, `game/ScreenReticle`.
- **Left, ME3:** the gameplay HUD is on the panel since 2026-11-16 (lane HU: `hudPanelGameplay`, ME1's `Hud()` defaults;
  the stereo plan in mode 2 by itself; research/le3-hud-panel.md); its combat HUD is unseen (no combat fixture). The crosshair
  is hidden since lane CH (2026-11-17; research/le3-hud-panel.md "The crosshair hidden"): `screenReticleHide` on, the sequels'
  one request (`plugin/ScreenReticleRequest.hpp`), `ScreenReticle`'s LE3 adapter zeroing the alpha of ME3's reticle movie
  (`SFXSFHandler_Reticle`) in gameplay, the scope view left to the game. Unseen in combat: its check is the combat save's
  (research/le3-combat-fixtures.md "The crosshair hidden").
- **Closes when:** an ME3 gameplay snapshot has the HUD on the panel layer and clean eyes, with the ring and no crosshair.
- **Waits for:** T02 for the layer order; the owner's ME3 combat save. **Who:** GF has `ScreenReticle`'s latent default; HU (2026-11-16) the ME3 HUD panel; CH (2026-11-17) ME3's crosshair.

#### T15 The cinema screen, its backdrop, the fade, and interrupts [R21]
- **State:** LE1 done · LE2 verify · LE3 verify
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME3's 3D screen seen in
  the FPC lanes (Khalisah's interview, the docking officer), its interrupts unseen; ME2's cinema seen (the m5-cinema run),
  Veetor's interrupt unseen (no pre-Veetor save).
- **Lives in:** `plugin/CineScreen`, `core/vr/CineScreen`, `plugin/CinemaBackdrop`, `plugin/TransitionFade`,
  `plugin/SequelCinema`; interrupts through `PadMerge::ConversationTriggers`.
- **ME3 (lane AU1, 2026-11-18):** the 3D screen is ME3's default as on ME1 and ME2 (the owner): every corroborated cinematic,
  whatever its game mode (it was admitted in modes 7 and 8 only), and our menu offers it (one capability,
  `renderer::Caps::cineScreen`, read by the menu and by `MevrSeams::CineScreenWanted`; the menu's "not available yet" gone).
  Not run in the game.
- **Left, ME2:** the timed interrupt at Veetor's door: a replayed trigger inside the prompt's window takes it and one
  outside doesn't. It needs a save that normal-loads before Veetor (research/le2-interrupt-acquisition.md): **made by lane
  BETA9** (2026-11-28, research/le2-tutorial-gates.md "Lane BETA9": `lazarus-fixture.py --state veetor`, then the game's own
  `mevr save 995`; normal-loaded; A at the door opens Veetor's conversation). **ME3:** no
  separate-eye cinema acceptance yet: snapshots in a conversation with ME2's run script, then its interrupt windows.
- **Waits for:** T05's fixtures. Part of ME2's first release (M5). **Who:** nobody yet.

#### T16 Scene-capture plumbing [R31; Forks 9]
- **State:** LE1 build · LE2 build · LE3 build
- **Lives in:** LE1's hooks inside `plugin/RenderLevers`; ME3's own `plugin/Le3SceneCapture`; shared already:
  `plugin/SceneCaptureTarget.hpp`, `core/vr/SceneCaptureScope`, `game/SceneCaptureRig`.
- **Left:** one scope helper parameterised by each game's addresses, which LE1 and ME3 both call (the LE1 part is a
  refactor). **ME2:** its capture hooks; the scope capture (T24) and the galaxy window (T42) come with them.
- **Closes when:** a scene capture renders into its own target without taking an eye on each game (LE1's symptom:
  research/47 "Why a capture took an eye").
- **Waits for:** the other session's galaxy work on `Le3SceneCapture`, and PL's on `RenderLevers`. **Who:** split between
  them; the unifying step has nobody yet.

#### T17 Performance modes and the first start's eye size [R35]
- **State:** LE1 done · LE2 eye size done, modes build (unmeasured) · LE3 eye size done, modes build (unmeasured)
- **Lives in:** `core/vr/PerformanceModes`, `plugin/MainMenuSettings`, `main_menu::FirstStartEyeSize`; the sequels' target rule
  `core/vr/RenderTarget`, their renderers' `renderer::GetRenderTarget`/`SetRenderTarget`.
- **Done (lane AU4, 2026-11-18):** the render size follows the headset as ME1's (the owner's "Follows headset like me1"): at the
  first VR start 0.85 of the eye, ME3 in multiples of 8, ME2 at least 16:9 (it draws no HUD on a near-square frame), written to
  `MELE2VR.ini`/`MELE3VR.ini` and GamerSettings for the next launch; Display's Render resolution and Upscale rows work on both.
  Seen on the fake headset: ME2 4096x2304 -> 2944x1656 (render thread 10.0 -> 8.1 ms, GPU 8.7 -> 6.1 ms), its HUD whole;
  ME3 at 1624x1656 in the combat fixture with its whole HUD. research/le3-flares-and-window.md section 6.
- **Done (lane AU9, 2026-11-18):** ME2's shape measured at 4:3 and 16:9 (question 18): it stays at least 16:9. At 4:3
  (3264x2448) every screen checked was whole (HUD, our menu, the pause menu, room screens, a conversation on the 3D screen,
  the galaxy map) except the game's power wheel at the hand (the cut-out took the frame's top band), for about 5% less GPU
  (0.4 ms) and 0.3 ms of render thread. research/le3-flares-and-window.md section 6.1.
- **Done (lane BETA4, 2026-11-27; research/60 "The sequels' modes"):** Display's Performance row on ME2 and ME3, ME1's three
  modes over the levers the sequels have (`vr::perf_modes::kSequelLevers`: the render size, FSR, the grass, ambient occlusion;
  no small-object cull, which their RenderLevers lacks, and no dynamic shadows, off for good there). Balanced is each sequel's
  shipped defaults exactly (the first start's 0.85 at the game's shape, FSR, grass 0.5, the game's own occlusion: `TestSequels`
  at both shapes and three headsets); Advanced's Grass, Ambient occlusion and FSR rows work there, the cull and shadows rows stay
  greyed. ME1's results unchanged (its tests, its preview pages).
- **Measured on ME2 (lane BETA11, 2026-11-28; [research/94](../research/94-sequel-performance-pass.md) section 6):** at
  Lazarus's catwalk, the owner's 2880-high eye, render thread / GPU (P3 clocks): Quality 10.1 / 10.2 ms, Balanced 9.8 / 8.6,
  Performance 9.0 / 7.1: the modes move the GPU 18% each way and the render thread hardly (the frame wait is the render
  thread's lever, T10). **FSR never runs on ME2** at its sizes (`plugin/Upscale` needs a source smaller than the eye in both
  axes; ME2's 16:9 is wider than any eye), so its modes' FSR is moot; ME3: research/94 section 7.
- **Left, ME2 and ME3:** the PS VR2's size and the modes' look in a headset.
- **Waits for:** T03 (FSR), T08. **Who:** nobody yet.

#### T18 The front end and the presentation hold [R22]
- **State:** LE1 done · LE2 done · LE3 done (fake headset; the owner's headset check open)
- **Lives in:** `plugin/PresentationHold` and `core/vr/PresentationHold` for all three games (the sequels through the common seams
  `FrontEndHold`, `FrontEndOnScreen`, `FrontEndBeforeTitle`, `HoldPlainVr`, `HoldLoadTail`; the game's mode mapped by
  `engine/GameAdapter.hpp`); the sequels' renderers call it in `me2_xr.cpp` (ME2) and `d3d_capture.cpp UpdatePresentationState`
  (ME3). research/56 "The sequels".
- **Done (lane FE, 2026-11-18):** the owner's "the menus are not reliably using our theater viewer" (ME2, 2026-11-17). Before:
  ME2's title on the flat panel and every load's end 0.27 s on a black 3D screen; ME3's title on Halcyon's flat cine panel. Now
  the title and its menus on ME1's 3D cinema screen on both, the boot and loads flat, ME2's load tail kept as the load.
  `[Cinematics] frontEnd` is ME1's key and default.
- **Left:** the owner's headset look at launch, title, main menu and a load on ME2 and ME3 (notes/headset-checklist.md).
- **Waits for:** nothing. **Who:** done (lane FE).

#### T19 The body's bounds for the culling camera [R29]
- **State:** LE1 done · LE2 done (pad seen) · LE3 built
- **Lives in:** `engine/BodyBounds`. Its cause on LE1 is Halcyon LE1's view offset; ArmIk's bounds flag already runs
  everywhere.
- **Done (lane AU4, 2026-11-18, the ME2 audit's REN-28):** the pad on every game (lane R2's and R3's addresses, the module on
  `runtime::Up()`); ME2's Save 4 with replayed hands: the hook in, the body's two meshes padded by 150 units.
- **Left:** LE1's repro on each sequel: look down with the head turned
  ([the gotcha](knowledge/gotchas/culling-camera-ahead-of-the-eye.md)); ME3's hook reached with tracked hands.
- **Waits for:** T21 on ME3 for a body to look at. **Who:** nobody yet.

#### T20 The spectator mirror, the streamer view [R30]
- **State:** LE1 verify · LE2 done (fake headset) · LE3 done (fake headset) (audit 2026-11-27; eye-view mirror default 2026-12-12)
  Before: LE1 verify · LE2 verify · LE3 verify (built 2026-11-23, the owner: a streamer view for promotional footage)
- **Update 2026-12-12:** Default `[Spectator] source = eyes` replaced the 3rd-render `SceneCapture2D` for `camera = head` across
  ME1, ME2 and ME3 with a GPU eye-view mirror (16:9 binocular horizontal + smooth cubic vertical extension `view = full`,
  horizon/damped border-free stabilization `stabilize = gentle`, curved quad layer composite, clean 3D cinema screen passthrough,
  zero 3rd scene render). `SceneCapture2D` stays for console free-cam (`at`/`follow`) and `source = capture`.
- **Lives in:** `game/Spectator` (every game, each game's reach), `plugin/Spectator` (every host), `core/vr/Spectator`; seams
  LE1 `MevrBridge::SpectatorPresent`/`SpectatorMirror`, the sequels' `MevrSeams::SpectatorPresent`/`SpectatorMirror`;
  HostServices v47 `eyeFovs`. How-to: docs/recording-promo.md; record: research/49 "2026-12-12".
- **Left:** real Quest 3 / headset OBS recording checking asymmetric binocular nasal-edge blend, `Full`/`Wide`/`Tight` framing
  and `Gentle`/`Strong` stabilization feel on foot and in vehicles (notes/headset-checklist.md).

### Body and weapons

#### T21 The body: arm IK, fingers, body follow, body scale, floor lock [G01, G03, G13, G14, G15]
- **State:** LE1 done · LE2 verify · LE3 verify (audit 2026-11-27)
  Before: LE1 done · LE2 build · LE3 verify
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** seen on both: arm IK,
  root-motion steps, the hands while walking (research/84), the forearm twist (902006cd), the base pose; ME3's body scale
  settling in the owner's session (72998dd2). Unseen: fingers, hand contact, the gun in either hand (`hands.ps1`, a
  `mod.fingers` snapshot).
- **Lives in:** `game/ArmIk`, `engine/BonePose`, `core/ik`, `game/Fingers`, `game/BodyFollow`, `game/BodyScale`,
  `plugin/FloorLock`. Guide: [vrik-porting-guide.md](vrik-porting-guide.md).
- **Left, ME2:** the floor lock's correction is measured on Save 4 (the final eye is the STAGE eye, 1.7526 m) and held
  through the vault's root-motion steps (`vr::floor_lock::MoveHold`, research/le2-traversal.md "The floor lock through the
  vault"; arm IK across the steps is on main since dc7c6f98); the calibration's manual height isn't wired; fingers and
  body scale have no in-game check. **ME3:** "the legs keep the run" is off (no Velocity read: declare the handle `kEveryGame`); fingers, body scale
  unverified. **Both:** body scale needs a recorded floor fixture (the fake headset's floor is at its head).
- **The forearm's twist, shared since 2026-11-26** (lane WRIST1, the owner's candy-wrapper wrist on all three games; research/14
  "The forearm's twist", `core/ik/ForearmTwist` from `ik::PoseArm`, `[Hands] forearmTwist = 1`): the roll the controller's hand
  adds about the forearm turns `<Side>ElbowTwist1/2` by 0.45 and 0.9 of it, the wrist keeping the rest; unit-tested; the
  in-game numbers and snapshots per game: research/14 (`tools/le2-halcyon-run/wrist.ps1`). Left: the owner's palms-up check in
  the headset on each game (notes/headset-checklist.md section 2); the per-outfit skin weighting (ME2's heavy armour skins the
  wrist half to `ElbowTwist1`) may want other shares.
- **Shared since 2026-11-18:** the body down (or up) to the head (`[Hands] crouchBody`, `TorsoGoal::crouch`, research/29 "The
  eyes inside the body"): squats and bends no longer put the eyes inside the body, on every game whose skeleton has both eye
  bones and both legs; measured offline on LE1's skeleton, the in-game run `tools/eyes-in-body.ps1` (ME1) not yet run. **Up
  too by default since 2026-11-19** (`crouchBodyUp = 1`, the owner's yes; an old file's 0 moved once): an L3 crouch while the
  player stands brings the body up to the view, the hands on the controllers (research/29 "The body up to a standing head").
- **Shared since 2026-11-18:** hand contact with other characters (`game/HandContact`, `[HandContact]`, research/73, ledger
  G59; the owner's design): the drawn hand stops at a person's body and slides along it while the controller goes on, a buzz
  on contact, nobody pushed; every game, on by default, built and unit-tested, not yet run in a game. **Since 2026-11-24 the
  gun in the hand** (research/73 section 5; the owner: "Alyx-like" collision, "move forward with your recommendations"): the
  gun stops at people and walls with the hand, the free hand stops at the gun, the shots come from the drawn gun; every game,
  on by default, unit-tested, not run in a game. **Since 2026-11-24 the gun in either hand** (research/89; the owner's answer:
  the squad's and the powers' controls mirror to the free hand): draw with the free hand at a holster, pass the gun by letting
  go with the gun hand while both hold it; the host publishes the controllers in role order (HostServices v49), the writer
  mirrors the hold onto Shepard's left arm; every game, on by default (`[Controls] eitherHand`), unit-tested, not run in a
  game. The gun as a prop (toss, flip, catch) was built 2026-11-25 and removed 2026-11-26 on the owner's word (research/89 section 9). Both seen on ME1's fake headset 2026-11-24 (research/73 section 5.3: the gun held off a door; research/89 section 6: the pass, the left-hand hold, the left hand's own draw).
- **Shared since 2026-11-18 (lane ANC, the owner's ME2 session's "almost magnetic" cover):** a crouch keeps first person
  (`ik::FirstPersonAnchor`: with the floor lock, or a crouch on foot out of cover, only the horizontal distance to Shepard's
  animated head decides; ME2's crouch had put his head 75 units from the view and arm IK's third-person anchor dropped the drawn
  body 0.5-0.76 m back to the pawn at every crouch) and a run never lowers the body (`TorsoGoal::crouchMaxDrop`: no deeper than
  the player's own head went; ME2's run had the body down 12-18 cm with the player standing): research/29 "The crouch that went
  third person" and "A run never lowers the body"; unit-tested (`tests/CrouchAnchorTests.cpp`, `tests/EyesInBodyTests.cpp`),
  ME1 too; in the game `tools/le2-halcyon-run/crouch-anchor.ps1` (not run).
- **Shared since 2026-11-21 (lane HAND1, the owner's "stuttering" hands while walking; research/84):** the arms' goals go into
  the frame the mesh is drawn in (`ik::GoalsInNextFrame`, `ik::NextTickShare`, `ik::NextYawTurn`, core/ik/GoalStep; game/ArmIk):
  the pose update writes them before the game turns the actor, and the view doesn't turn with it, so each tick of the pawn's turn
  drew the wrists 0.68 cm a degree off the controllers (ME1 p95 1.3-1.5 cm while walking at 137 fps, ME2 holstered and ME3
  3.2-8.3 cm at 91 fps);
  after it p95 0.03-0.07 cm on ME1, 0.13-0.54 on ME2 and 0.14-1.15 on ME3, the first tick of a turn left (8-10 cm in a run). Measured with `mevr armik trace`
  (game/HandsTrace), `tools/le2-halcyon-run/hands.ps1`, `tools/hands-audit.py`; `mevr armik next off` the broken run; every game.
- **Backing up with the weapon away** (lane M2W, 2026-11-18): the legs run 120 degrees off the motion on ME1 and ME2 (no
  backward run exploring): [question 19](#open-owner-questions), research/29 "Backing up on the sequels".
- **Closes when:** snapshot `mod.armIk.hands` puts each wrist on its controller through a vault; `mod.fingers` follows
  a replayed trigger and grip; the ME3 null-height run's script passes on ME2's Save 4.
- **Waits for:** nothing (T04 declared the ME3 Velocity handle, 2026-11-16: see it in a walk). **Who:** C4 (C2's successor).

#### T22 Aim and the gun: hand aim, the drawn gun, the two-handed grip [G02, G04, G05]
- **State:** LE1 done · LE2 verify · LE3 verify
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME2's aim and muzzle seen,
  the support grip unseen (only with the rule forced); ME3's shots fired on the combat fixture for AU8's zoomed rule but the
  barrel alignment never logged: `hand aim: shot N:` on `me3-combat.ps1` closes it.
- **Lives in:** `game/HandAim`, `game/Weapon`, `game/SupportGrip`, `plugin/PadMerge`.
- **Left, ME2:** the support grip has only its unit test: a replay with the left grip in the zone, then snapshot
  `supportGrip`. **ME3:** hand aim, the weapon frame (the SMG as its own type) and the grip all need the combat fixture.
- **Closes when:** shots land along the barrel with the controller turned 30 degrees off the view, through a one- to
  two-hand change, on each sequel.
- **Waits for:** T05's ME3 combat fixture. **Who:** C2.

#### T23 No camera recoil: the view level, the gun kick, the shakes off [G09, G10, G11]
- **State:** LE1 done · LE2 verify · LE3 verify (audit 2026-11-27)
  Before: LE1 done · LE2 verify · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ViewLevel, GunKick and
  CameraShake are `run` on LE3 since a10833f0 (the generated module table): "ViewLevel is LE1/LE2 only, the kick has no
  source, the shake is a stub" no longer holds; never run in a fight (ledger G09-G11). ME2's view level and kick seen, the
  aim-assist zeroing unmeasured.
- **Lives in:** `game/ViewLevel`, `game/GunKick` (`core/ik/GunKick`), `game/CameraShake`.
- **Left, ME2:** the aim-assist zeroing is unmeasured, and which gun shakes exist is unverified. **ME3:** none of the
  three runs: `ViewLevel` is `#if LE1 || LE2`, the gun kick has no shot source, `CameraShake` is a stub. ME3 has all 29
  names `ViewLevel` uses (`python tools/le2-name-audit.py --game LE3 game/ViewLevel`): a handler on ME3's recoil call
  gives the level view and the kick's shot source together.
- **Closes when:** the view's pitch and roll stay 0 through 20 shots and `gun kick: first kick` logs, on each sequel.
- **Waits for:** T05's ME3 combat fixture. **Who:** nobody yet (nearest: C2).

#### T24 Sights and scopes [G06, G07]
- **State:** LE1 done · LE2 done (fake headset) · LE3 verify (audit 2026-11-27)
  Before: LE1 done · LE2 build · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME2's sights seen
  (`sights.ps1`) and its scope capture at 3.5x and 7x; ME3's scope capture seen (AU6, 3.5x and 7x), its dot and holo unseen
  (`sights.ps1 -Game LE3`). This entry and ledger G07 had contradicted each other.
- **Lives in:** `game/Sights`, `core/vr/Ads`, `plugin/SightLayers`, `game/ScopeParts`, `game/ScopeCapture`,
  `plugin/ScopeCaptureSource`. Plan: research/le2-le3-vr-optics.md "LE2 implementation and first headset run", steps 1-3.
- **Left, ME2 and ME3:** the mod's side is ME1's path on every game since 4e6cc18b (rule 30; research/le2-vrik.md "The
  sights on the sequels, mod side"): the alignment assist, the shots' convergence, a scope's aimed fire, ADS and the
  lens part's hide. Seen on ME2 by script (`tools/le2-halcyon-run/sights.ps1`, Save 4, 2026-11-16): the pistol's dot in
  the right eye and the shots on what the sight line hits; the sniper rifle's ADS, its picture over the scope, its
  `Scope_Eye` sight bone and aimed fire 10.0 -> 0.0. **The scope capture on both sequels since 0601ef40** (lane AU3, ME1's
  module, the sequel hosts serve `setScopeCapture`; no post-process chain there, `engine::adapter::kCapturePostProcess`): on
  ME2's Save 4 the picture came from the capture at 3.5x and 7x (`sights.pictureSource`); ME3's not seen yet (its fixture has
  no sniper; `mevr give <class>` needs the class loaded, and ME3 loads a weapon's package for the loadout only). Left: per-model
  optic profiles (ME1's `vr::sights::OpticFor` is
  keyed by mesh name, and ME2 reuses ME1's names for other models: its Mantis is `WPN_SNPa_MDL`) need a game key and
  measured numbers per model; on the fake headset ME2's pistol ring stands a hand's width left of the gun (the eyes take
  the monitor's shape there: a headset check). **ME3:** all of it in a game; aim modes and installed optic mods change
  the profile.
- **Closes when:** a scoped shot hits the sight line and the `sights:` lines name the game's own sight bones, with a
  sniper-rifle fixture per game (ME2's: done 2026-11-16, but for the scope capture).
- **Waits for:** a sniper rifle in ME3's combat fixture (the scope capture's check there). **Who:** C4; the capture AU3.

#### T25 Holsters, and only holsters draw [G08]
- **State:** LE1 done · LE2 verify · LE3 verify (audit 2026-11-27)
  Before: LE1 done · LE2 verify · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME3 seen: the put-away in
  0.95 s, the refusals, the hip draw (AU2, research/le3-combat-fixtures.md); unseen: the heavy weapon's refusal; the grab
  buffer's draw-follow is ME1-only. ME2 seen; unseen: the combat let-go (CV2) and the SMG slot.
- **Quick grabs** (2026-11-26, research/19 section 14, the owner's "I had to be much slower and deliberate"): the grab buffer
  (`[Holsters] grabBufferS`, every game, `core/ik/BodySlots`, unit-tested; seen on ME1's fake headset, late and early) and, on
  ME1, a grab's draw followed until the game takes it, and a weapon-away cast's finished power no longer keeps the pawn busy
  3 s (game/PowerWheel clears its animation flags; seen: the draw in hand 0.6 s after a Throw instead of 3.7 s).
  **Left:** the sequels' draw isn't followed yet (their click still comes at the call). **Lane BETA12 (2026-11-28):** ported
  (research/19 section 14 "The sequels"): `DrawWait` every game's, the sequels' try their own draw again, the blocker their
  pawn's busy questions; `mevr weapon follow on|off`, `tools/le2-halcyon-run/draw-follow.ps1`. ME3's main menu Holster wired
  to the shared put-away (`holsters::PutAway`): seen by console on the combat fixture (`mevr omni holster`: `holsters: the main
  menu's Holster: the assault rifle goes back in its holster (SFXInventoryManager.SetCurrentWeapon(None) ...)`, holstered
  after 0.17 s). **The owner, 2026-11-28:** "for holstering weapons, the player would just need to let go, it wouldn't need
  its own button": ME3's bar shows no Holster row (`holster_hidden`); the request stays for tests.
- **Lives in:** `game/Holsters` (one module, each game's names in its adapter), `core/ik/BodySlots`.
- **Done on ME2** (2026-11-16, research/le2-vrik.md "Holsters on the sequels"): the draw (`BioPlayerController.SwitchWeapon`,
  then `BioPawnBehavior.SetActionState(1)`), the holster (`SFXGameModeDefault.TryHolster`), the right grip holding the gun
  (no RB from it; the right stick click's hold opens the power wheel, ME1's rule since 2026-11-17), and only holsters draw (rule 31: the trigger, the aim trigger, reload and
  the weapon cycling refused with the weapon away, `BioPlayerInput.IsCombatEnabled` answered false for their call).
  Seen by script: the assault rifle at the right shoulder and the pistol at the right hip drawn and holstered, four
  trigger pulls with the weapon away refused, three vaults with the right grip holding the pistol; ME1 at the same pose
  unchanged. **The SMG's slot** (lane WP, 2026-11-16, research/le2-vrik.md "A body slot for the SMG"): `thighRight`, the
  front of the right thigh, a fifth `core/ik/BodySlots` slot (off on ME1, which has no SMG); the default, a recommendation
  until the owner's headset check; not seen in the game (Save 4's Soldier carries none). **The small of the back as the
  other option** (lane SG, 2026-11-17, the owner's ask; research/le2-vrik.md "The SMG at the small of the back"):
  `[Holsters] smgSlot = thighRight | lowerBack`, thighRight still the default (**the owner's question:** which default);
  `lowerBack` from the games' own lower-back socket (`EASlot_LowerBack`, `Socket_06`: the shotgun's in both games; the
  games hang the SMG at the pistol's `EASlot_Holster`, the left side of the waist, never at the lower back), and a right hand
  lost there keeps its last place on the body for `lostHandHoldS` (0.75 s) so a squeeze while the headset can't see it still
  draws. **ME3** (lane WP, research/le2-vrik.md
  "ME3's holsters, from its own script"): ME3 has no holstered state on a mission and its TryHolster only leaves cover, so
  TryHolster is never called there; the holster is the game's own put-down into no weapon
  (`SFXInventoryManager.SetCurrentWeapon(None)`) behind `[Holsters] le3PutAway`, **1 by default since 2026-11-18** (the owner;
  lane AU2 ran `holsters.ps1 -Game LE3` on the combat fixture: put away at the shoulder in 0.95 s, four trigger pulls refused,
  the pistol drawn at the hip and put away again, the release grace; research/le3-combat-fixtures.md "A combat fixture by
  console"; an old file's 0 moves once, marker `le3PutAwayMoved`), and only holsters draw is ME2's rule with "away" = weapons carried, none
  equipped. ME2's release grace seen since (back after 0.20 s, holstered after 0.93 s). **Left, ME2:** the SMG's slot with a
  class that carries one. **ME3:** done (above); left: a power cast, cover and a reload with the gun away and after (the
  menu's Holster button is gone on every game since 2026-11-28: the owner's let-go rule).
  **The review of 57ae5b4e** (lane FX2, 2026-11-17, research/le2-vrik.md "The sequels' controls after the review of
  57ae5b4e"): ME1's power wheel hold on both sequels (an R3 tap quick-cast power 2 on ME2); a grab where the game allows no
  combat refused (`IsCombatEnabled`); ME2's refused holster felt as a refusal; `ZoomedAimError`'s flag put back in a
  `__finally`. Run on ME2 before and after. **The owner's answers of 2026-11-17** (questions 13-15, lane CTL,
  research/le2-vrik.md "The right stick click, the heavy weapon and ME1's refused draw"): the click the mod owns is kept from
  the game on the sequels (no R3: ME2's area map and radar, ME3's point of interest and area map; the map on the omni-tool's
  Map entry), ME1's R3 still reaching the game (Halcyon LE1's recenter reads it there, ME1's R3 is a zoomed scope's step);
  ME3's heavy weapon in hand refuses a grab at a slot (`body_slots::Input::switchLosesHeld`, unit-tested; ME2's switch keeps
  its heavy weapon); a draw where the game allows no combat is refused with the refusal buzz on every game, ME1 included.
  ME3's heavy weapon waits for a combat fixture (research/le3-combat-fixtures.md).
  **The owner's firefights, 2026-11-18** (lane CV2, research/le2-vrik.md "A gun let go in a fight"): "in firefights I'd let go
  and it would still be in my hand": ME2's TryHolster refuses in combat (6 of 16 let-gos in the run). Now a let-go in a fight
  holsters by TryHolster's own last step (`BioPawnBehavior.SetActionState(0)`; `[Holsters] combatHolster = 0` the old
  refusal), a let-go mid-reload, mid-power or mid-transition waits up to 4 s, and a draw nobody asked for (the wheels' close,
  a fight's start, a script: `SetActionState(1)` routes no hook refuses) is put back at once unless a power needs it. Not run
  (the owner in the headset).
- **Closes when:** a replayed grip at the hip slot draws the pistol and letting go there holsters it, on each sequel; on ME2
  also a let-go in a fight and after the hand power wheel's close.
- **Waits for:** T05's ME3 combat fixture. Part of ME2's first release (M3.4). **Who:** WP (after C4).

#### T26 The reload by hand [G41]
- **State:** LE1 n/a · LE2 later · LE3 later
- **Why later:** the owner, 2026-11-16: "putting my left hand to the hip makes no sense ... So don't enable that flow."
  Off by default on both sequels since then (`[Reload] enabled = 0`; an older file's 1 moved to 0 once, marker
  `enabledMoved`; lane RL); the code stays for a gesture redesigned with the owner. The game's own reload button and its
  automatic reload work as always. Apart from the gesture (2026-11-29, the owner blocked at Lazarus's reload tutorial): an
  empty magazine reloads itself once the gun is in the right hand (`[Reload] onEmpty`, on; research/le2-tutorial-gates.md
  LS10, its check `lazarus-gates.ps1 -Phases ls10-draw` after LS7: seen on ME2 2026-11-29, the tutorial's save followed;
  ME3 not run). And B on foot reloads (`[Reload] bButton`; on Y for an hour, then B and Y swapped, Y is squad placement, the owner 2026-11-29: the game's TryReload called by the mod, the
  press kept from the game, ME1's Y untouched; seen on ME2 by `lazarus-gates.ps1 -Phases y`, ME3 not run; docs/systems/
  weapons.md "The reload"). What follows is the record of the first gesture.
- **Lives in:** `game/Reload` (the adapter), `core/vr/PhysicalReloadRequest.hpp` (the coordinator, 18 tests) and `core/vr/ReloadGesture` (the gesture:
  the pouch, the clip held, the receiver entered from outside, Overlord's contact invariants; unit-tested with the
  coordinator, 2026-11-16, research/le2-vrik.md "The reload by hand: the gesture's core"), with `core/ik/BodySlots` for
  the clip pouch and `core/ik/Vent`'s receiver zone. ME1 has heat, not clips: its counterpart is the vent.
- **Built** (lane WP, 2026-11-16, research/le2-vrik.md "The reload by hand: the game's side"): `game/Reload`, one module for
  both sequels (off on ME1): the pouch a left-hand body slot (`[Reload] pouch`, the left hip), the receiver `[Vent]`'s zone, the
  coordinator's identities and grant, the request through the button's own `SFXGameModeDefault.TryReload` (state-aware, never
  DoReload or R), the game's ammo observed for the feedback. **Seen on ME2** (Save 4): 12/0/60 -> one shot 11/1/60 -> the
  replayed gesture 12/0/59 (`reloaded after 1.50 s`), a full magazine refused; the game's R and automatic reload stay.
- **Seen:** nothing yet (no clip in the hand or going in); the game's assets, the clip prop and the gesture's options for
  the owner to choose (the hip pouch rejected 2026-11-16): research/thermal-clips.md.
- **Left:** empty, no-reserve and cancelled reloads; contact geometry from Overlord's reviewed pieces (research/
  le2-overlord-reload-reuse.md); ME3's run with a combat fixture.
- **Closes when:** the Freedom's Progress pistol baseline (12/0/60, 11/1/60, 12/0/59) is reproduced by a replayed
  gesture instead of `R`; empty, partial, no-reserve and cancelled reloads conserve ammo; ME3 the same with its fixture.
- **Waits for:** the gesture's redesign with the owner (its options: research/thermal-clips.md); then T05's ME3 combat fixture for ME3. Was part of ME2's first
  release (M3.5) until the owner's decision. **Who:** nobody until the redesign.

#### T27 Guided calibration and hand calibration [G16]
- **State:** LE1 done · LE2 headset · LE3 headset
- **Lives in:** `plugin/Calibration`, `game/BodyCalibration`, `game/HandCalibration`; the measurements in one file for the
  three games, `core/vr/CalibrationFile` (`%LOCALAPPDATA%\MEVR\calibration.ini`).
- **Done (lane AU7, 2026-11-18, 88e9a775; research/25 section 17.1):** one calibration for the trilogy (the owner's answer to
  the ME2 audit's question 4): the host takes each controller type once from the newest of the three games' inis at attach,
  every game reads and writes the shared file; `[Calibration] use`, `eye`, `grabOffset` stay per game; a
  `[Calibration.<key>.<GAME>]` section overrides keys for one game. Fake headset: ME1 applied the same values before and after
  (147 of 147 values copied identical), ME2 on Save 4 applied ME1's, no first-run prompt.
- **Left:** a headset run on each sequel: the fake headset has no interaction profile, so nothing by script can show it
  (`[Debug] calibrationKey` stands in for the key in dev builds); ME3's read of the shared file on Save 31.
- **The weapon sight picture (2026-12-08, [research/126](../research/126-weapon-sight-picture.md); docs/systems/weapons.md
  "The weapon sight picture"):** Fixed grip / Calibrated in Controls > Weapon drawn, every game at once: one shared core
  (`core/vr/GunHold.hpp`, mevr-tests `GunHold`) under the shared `body_calibration::StanceFor`, the Gun angle per controller
  type in calibration.ini (`[ManualCalibration.<key>] gunPitchDeg`); Calibrated now gives every long gun in one hand the
  pistol's hold (`[Controls] riflesOneHanded`). **Left:** the headset feel on each controller type (notes/headset-checklist.md
  "The weapon sight picture"); the default pitches are one person's holds, [verify] with a second player.

#### T28 The game's camera collision off in first person [G12]
- **State:** LE1 done · LE2 n/a · LE3 n/a
- **Lives in:** `game/CameraCollision` (LE1); on the sequels Halcyon's own `FpApplyOffset` clears the flag.
- **Done (lane FP3, 2026-11-17; research/trilogy-first-person.md section 3):** `mevr camera trace` (ME3 too now, with the
  camera mode's `bCollisionEnabled` on the sequels) read the flag 0 in every tick on ME2's Save 4 and ME3's Save 31, and the
  game camera's offset from the pawn didn't move while the stick pressed Shepard into walls forward and backward. Nothing to
  port.
- **Left, ME3:** the `SFXCameraMode_Interpolate` object's own flag isn't cleared (only its To): trace a draw on the combat
  fixture; if `modeCollision` reads 1 there with the offset dropping, clear it in `FpApplyOffset`'s Interpolate branch as
  ME2 does. **Who:** whoever runs the ME3 combat fixture.

#### T29 Weapon drawn like exploring: the constant eye, linear walking, the draw rate [G18]
- **State:** LE1 done · LE2 verify · LE3 verify (audit 2026-11-27)
  Before: LE1 done · LE2 build · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME2 seen: the
  acceleration, the speed from the push, the stop, the draw rate, the constant eye; the late-start fix unseen
  (`posture-walk.ps1 -Phases start`). ME3 seen: start and stop, the eye at the face, the push speed; the slip after a
  180-degree turn is open (research/38).
- **Lives in:** `game/CombatStance`, `core/vr/CombatStance`, seam `ConstantFpEye`.
- **Done (0601ef40, lane AU3):** section C on both sequels: the pawn's acceleration by ME1's rule (`cs::WantedAccelRate`;
  neither sequel has the four speed ramps), ME2's start/stop/skid flags off (ME3 has none), `movement: response:` measured.
  ME2's Save 4: a straight full push 0, 398, 400 u/s at 0, 0.1, 0.2 s (was 0, 49, 122). ME3's Save 31: no change (its start
  is `SFXModule_Locomotion`'s timers, not the acceleration).
- **Left, ME2 and ME3:** ME2's stop (374 -> 158 u/s in 0.1 s, ~60 still at 0.8 s, before and after: its lever unread); the
  speed from the push (half a push walks at the game's 75 u/s; the move functions unfound: `mevr calltrace`); the constant
  eye (ME2's camera moves ~7 cm on a draw, and its modes' hooks differ, so a seam in `FpApplyOffset` asking ME1's rule, not a
  table pin); the draw rate (each game's WeaponEquip node); ME3's start and stop are `SFXModule_Locomotion`'s.
  The constant eye's seam needs no new game fact: `SFXCameraMode.HookOffset` is at +0x1A8 on ME2 (`Offset` +0x19C) and at
  ME1's +0xC0 on ME3 (`Offset` +0xB4), so one `MevrSeams::ConstantFpEye` (ME1's `HalcyonBridge` body, its mode read per game)
  called where le2's and le3's `FpApplyOffset` write a standing state's offset gives every game ME1's rule.
- **Done (lane AU5, 2026-11-18):** the constant eye on both sequels, one seam `MevrSeams::ConstantFpEye` in
  `plugin/HalcyonSequelBridge.cpp` asked by le2's and le3's `FpApplyOffset` (research/38 "The sequels' constant eye"). Seen on
  ME3: its Combat mode hooks (-30, 20, 90) against Explore's (0, 0, 120), and the renderer's one Offset had put the eye 0.7 m
  behind Shepard's head in every fight; now Combat's Offset is (5, 20, 35), the eye where exploring has it. Seen on ME2 too
  (Save 4: Combat hooks (-30, 0, 100), Offset now (-65, 0, 15), the camera where exploring has it). ME2's move function is
  `PlayerWalking.PlayerMoveCombatOrExplore` (traced; for the speed from the push).
  ME3's start: its player pawn has no `SFXModule_Locomotion` (`mevr loco`), the root-motion flags are 0; AU3's slow start
  included a turn (the replay reversed the stick); exploring 0, 12, 230, 400 u/s at 0..0.4 s, combat 350 within 0.1 s.
- **Done (lane AU6, 2026-11-18):** ME3's explore eye at Shepard's face (dadb7461; the owner's answer below): forward 34 units of
  the head bone exploring, 26 in combat, arm IK first person in a fight, and the sniper's scope capture seen on ME3 (3.5x, 7x).
  The speed from the push on both sequels (c8f6987e: `BioPawn.fMoveMag` after their move functions; half a push 167 u/s on ME2,
  146 on ME3, was 75), ME2's stop at once exploring (the move function's 0.5 s blend skipped: 0 in 65 ms, was 0.5 s), the draw
  rate on both (ME2's rifle in hand 0.16 s, was 0.62; holstered 0.16 s, was 1.13 on ME2 and 0.66-0.95 on ME3). Research/38
  "The sequels' walk and draw".
- **Done (lane AU9, 2026-11-18):** ME3's exploring start and stop (the owner's option A): the limiter is the explore tree's
  `BioAnimNodeLocomotionStart` nodes asking the pawn for their animation's root motion as acceleration (RMM_Accel) for the
  start's first ~0.25 s, and `BioAnimNodeLocomotionStop` the same after a let-go; ME1's `[Hands] startStopAnims = 0` answers both
  with RMM_Ignore in VR on foot (`UpdateStartSteps`). Exploring on the Normandy a full push runs at 0.1 s (0, 389, 389 u/s at
  0, 0.1, 0.2 s; was 0, 3-12, 152-253), half a push 189 at once; the stop stays a stop (the stop animation had walked the pawn
  on 16-38 units over 0.5 s). The response's per-tick trace (`movement: response ticks`) and `mevr loco start game|on`.
  research/38 "ME3's exploring start and stop".
- **Done (lane M2W, 2026-11-18):** ME2's late start ("a noticeable delay" in the headset): the same nodes and request list as
  ME3's (a turned start 0, 0, 7, 206-284 u/s with RootMotionMode 3 throughout, the stop animation's 3 after every let-go;
  ME1's flags already off), so AU9's `UpdateStartSteps` runs on ME2 too, its trace names the requests there and `mevr loco
  start game|on` is ME2's switch (research/38 "ME2's late start"). [verify]: `tools/le2-halcyon-run/posture-walk.ps1 -Phases
  start`.
- **Left:** the stance (off on ME1 too); a sideways slip at the end of a push after a 180-degree explore turn on ME3 (with and
  without the fix; research/38 item 5); ME2's start in the game with the fix.
- **Closes when:** `movement: response:` shows a run within 0.1 s of the push and half a push walking, on each sequel.
- **Waits for:** nothing. **Who:** AU3 (the walk), AU5 (the constant eye); the rest nobody yet.

### Movement

#### T30 Comfort: turning, the vignette, walking toward the hand; one movement-admission query [G17; Forks 11]
- **State:** LE1 done · LE2 verify · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** the "six copies" of the
  movement admission are one; ME2's snap and smooth turn and the walk toward the hand unseen; ME3 one admission since
  50d03b2a, its vignette fixed 2026-11-25.
- **Lives in:** `game/Comfort`, `core/vr/Comfort`, `plugin/Vignette`.
- **Left, ME2:** its protected run timed out before the game started: two right-stick flicks, a hand-yawed walk, a menu
  opened with the sticks held ([le2-m6-native-checks.md](le2-m6-native-checks.md)). **ME3:** the same check, and its
  movement-admission test exists six times (`Comfort`, `ArmIk`, `Posture`, `Sprint`, `Melee`, `Le3Traversal`): one
  `game/Player` query that returns the reasons, which ME2 can use too.
- **Waits for:** nothing. **Who:** nobody yet.

#### T31 Cover without snapping, and the physical crouch [G39, G40]
- **State:** LE1 done · LE2 headset · LE3 verify
- **Lane BETA9 (2026-11-27/28, research/le2-tutorial-gates.md "Lane BETA9"; research/23 10.8.5 "Lane BETA9"):** **the hitbox A/B
  on ME2: the drawn body** (the drones' shots hit the drawn body 0.56 m beside the pawn at the standing rate; nothing built for
  bullets); Lazarus's LS90, LS95, LS100 and LS110 pass from a state-90 fixture (to the Minuteman Station; LS120's call and the
  station's points gate open); Freedom's Progress's follower check still open (its volumes' places unknown); `mevr god on` (the
  console's `god` does nothing in the shipped ME2).
- **Lane BETA6 (2026-11-27, research/le2-tutorial-gates.md "Lane BETA6"; research/23 10.8.5):** Lazarus's LS65 (Jacob's Pull,
  now a working squad power order), LS80 (Wilson's conversation), LS82 (the medi-gel pickup: Wilson joins), LS85 (First Aid from
  the hand wheel: its `OnCastAt` on the player, the damage loop on Wilson stopped) and LS87 (Wilson's Overload ordered) pass on
  the fake headset; BETA5's open LS85 was its fixture (state 85 skipped LS82, so Wilson wasn't in the squad). The hitbox A/B
  (10.8.5) not run: no shooter that fires at Shepard was found in the reachable fixtures (Save 4's factory drones idle, Lazarus's
  mechs asked their weapons' fire interval but no `InstantFire`, `FireAmmunition` or `TakeDamage` on Shepard came in 34 s); see 10.8.5 "Lane BETA6".
- **Lane BETA3 (2026-11-27, research/le2-tutorial-gates.md):** the census of Lazarus's and Freedom's Progress's gates; LS7 yes again and LS10 end to end on the fake headset (the game's automatic reload fires `SFXSeqEvt_TutorialReload`); still unseen: LS36 (heavy weapon by the game's wheel), LS65 (Pull at a squad), LS85 (FirstAid), Freedom's Progress's squad-direction cover volumes.
- **Lane BETA5 (2026-11-27, research/le2-tutorial-gates.md "Lane BETA5"):** a script's forced cover refused for the VR player (`SFXSeqAct_ForcePlayerIntoCover`, ME2 and ME3, any game mode: `game/ScriptedCover`, `vr::scripted_cover::DecideEntry`); LS65's own op, run while a save at state 65 loads, refused; LS35 and LS36 (the heavy weapon by the game's wheel: the left trigger, the left stick, A) pass from a run fixture (`tools/le2-halcyon-run/lazarus-fixture.py`); LS65's Pull (Jacob's, a squad order) and LS85's First Aid open.
- **Lives in:** `engine/CoverAcquire`, `game/VrCover`, `core/vr/VrCover`, `game/Posture`; ME3's facts in
  `game/Le3Cover.inc`.
- **Left, ME2:** recheck crouch, protection and the vault on the current build with standing and seated calibration.
  **The owner's headset run, 2026-11-18** (lane CV2, research/23 sections 7.6 and 7.7): "almost magnetic" cover: the run's log
  shows no cover entry of the game's (IsInCover never true, both A presses at cover refused); the drawn body's jump at each
  crouch (arm IK's third-person anchor) is fixed since lane ANC (2026-11-18, T21: a crouch keeps first person); a cover watch (`posture: cover watch:`) names whatever moves Shepard
  near cover next time. Protection: 0 of 164 hits covered: the eye line was open over the barriers to hovering drones; **the
  level look** (the game's own cone ignores the shooter's height) on ME2 and ME3, `[Cover] judge = either` by default, and
  every hit's detail logged. Not run (the owner in the headset).
  **ME3:** no snapping by default since 2026-11-17 (lane FP3: `[Hands] noCover`, ME1's and ME2's key and default; VR cover's
  real-slot damage rule follows it, every answer logged; research/trilogy-first-person.md section 2), but neither has an
  in-game result (Save 31 has no cover): research/le3-combat-fixtures.md "First on the combat save". Lane FX3 (2026-11-17):
  one refusal rule for the three games (`ik::posture::RefuseCoverSnap`, unit-tested; ME3's had also asked for the host's
  controls and native movement and failed open), the take-cover prompt hidden as ME2's, first person kept in cover; their
  checks are "The cover checks lane FX3 added" in the same fixture note. The crouch has no in-game result either.
  **Lane M2W (2026-11-18, the owner's ME2 session; research/23 section 8):** the crouch follows the player (`[Hands]
  crouchFollow`, on: a change the game makes against the real posture, not L3's, put back once its reason is over; ME2 stands
  a crouched Shepard up to walk with the weapon away, so he crouches again when he stops; the game insisting wins), L3 is the
  crouch toggle on the sequels as on ME1 (`[Hands] crouchClick`, on; kept from the game, whose L3 is ME2's map and objective
  radar and ME3's point of interest), and the margin and the lean (`crouchMinDropM` 0.25, `crouchLeanRatio` 1.0), on by
  default on every game since the owner's answer to [question 20](#open-owner-questions) (2026-11-18). In the game: `tools/le2-halcyon-run/posture-walk.ps1 -Phases crouch,l3`.
  **Lane CCV (2026-11-19, the owner's yes; research/23 section 7.8):** crouched behind a low wall counts as cover whatever the
  real eyes: while the game has Shepard crouched (L3, the physical crouch, a seated player's L3), every look of VR cover traces
  from his crouched head over his floor (`vr::cover::JudgingEyes`: his animated head bone, every game, ME1 included), never above the real eyes;
  each hit's line names the eyes; `tools/le2-halcyon-run/crouched-cover.ps1` checks it on ME2.
  **Lane CRCH1 (2026-11-27, the owner's Lazarus report; research/23 section 10):** three bugs fixed: the crouch stopped
  following after a few crouched pushes of the stick (ME1 and ME2 stand Shepard up at the push before he moves; two such stands
  counted as the game insisting: `ik::posture::FollowGateFor`, the stick pushed is a passing reason, every game), a knee bend
  with a step was a lean (`ik::posture::LeanDepthLimit`: a drop to the calibrated crouch is a crouch, every game), and ME3's
  crouched head stood (its animation crouches only in cover: VR cover judges from its low-cover pose's head, 0.80 m,
  `engine::adapter::kCrouchedHeadOutOfCoverUnits`). ME2 on the fake headset from the owner's Lazarus save
  (`tools/le2-halcyon-run/cover-crouch.ps1`): a real step and squat at LS7, both at once, crouched pushes, L3, a seated player's
  L3 (`[Debug] playPosition`), and the native LS15/LS25 tutorials fired by their own op, each heard yes; VR cover and the shields'
  wait again on Save 4. ME3 on the combat fixture: no snap, the physical crouch, L3, hits judged one by one. ME1: the same
  replays, unchanged but for the stick's fix. **Left:** ME3's covered hit and the Earth prologue's checks (no fixture: research/23
  10.4), the headset checks, and the owner's questions in research/23 10.7 (the hitbox options of 10.6, a crouched walk with the
  weapon away, the lean's depth limit).
  **Lane BETA4 (2026-11-27, offline; research/23 section 10.8): which shape the shots test.** On all three games an enemy's
  bullet is a zero-extent line check, which passes the pawn's cylinder (`BioPawn.CollisionCylinder.BlockZeroExtent = false`) and
  stops only on the skeletal mesh's physics bodies, posed at the bones our bone writes set: the hitbox already is the drawn body (its
  slide up to 0.75 m, the squat, the lean), and the sequels' enemies aim at the drawn chest (aim node 4 through `GetBoneMatrix`).
  What stays at the pawn: swept boxes (ME1's grenades and line powers, sized projectiles and shotgun traces), area damage, the cover
  cone, and ME1's aim point [verify]. Options revised in 10.8.4 (recommendation: build nothing for bullets); the in-game hit-rate
  A/B that confirms it on each game is 10.8.5.
- **Closes when:** `mevr cover hit` shows no damage covered and full damage exposed, and A never snaps, on each sequel.
  ME2 also: the shields' wait before recharging is two thirds behind cover (`mevr cover regen`), whole exposed (the faster
  recharge, granted 2026-11-16 and built by lane GR: research/23 section 7.5; ME1 and ME3 have no such rule).
- **Waits for:** T05's ME3 combat fixture. See [question 2](#open-owner-questions). **Who:** lane GR (the recharge).

#### T32 Sprint [G58]
- **State:** LE1 headset · LE2 headset · LE3 headset (each run on the fake headset 2026-11-16: research/trilogy-sprint.md)
- **Lives in:** `game/Sprint`, `core/vr/Sprint`: one module and rule for the three since 2026-11-16 (lane GR, the owner's
  "Unified sprint", [question 6](#open-owner-questions)): StormOn runs, its intent (`bWantsToStorm`) is withdrawn by both
  hooks' post-handlers (the binding's hold reaches StormOn through ProcessEvent: the old script-hook skip never fired, so
  ME1 ran the game's own sprint until then), the faster run raises the run speeds the game reads. Per game: ME3's native
  admission, ME2 not in the game's own cover. No ME2 fact forces its native Storm.
- **Left:** the sprint's feel and heading in a headset on each game (ME1's faster run is new to players: it never ran before);
  ME3 off the Normandy; a sprint with a weapon drawn.

#### T33 Traversal: vault, climb, ladder, evade [sequel-only; Forks 4]
- **State:** LE1 n/a · LE2 build · LE3 build (the double A at cover on by default since lane BETA8's run, 2026-11-28; run on
  the fake headset, the headset check pending)
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** **ME3 has no default route
  to a vault or a climb-up for players:** the double-A vault and climb are opt-in (`le3DoubleTap` false, `src/mod/Mod.cpp`),
  cover snapping is refused and the sprint withdraws the storm intent (`game/Le3Traversal.cpp`), so `TryEarlyMantle` is
  unlikely to be reached. Beta blocker B2: a census of the main path's mantle and climb nodes, ME2's double A with the step
  to the slot on ME3, on after the owner's yes.
- **Lane BETA4 (2026-11-27, offline; research/81 section 9):** the census B2 asked for, by rule from the levels' own
  navigation (the scanner's new `--nav-graph <BioP_package>`, `tools/conversation-scan/NavGraph.cs`: the persistent level and
  every package it streams, its floor regions, each traversal reach spec judged a `bridge` when it is the only link between two
  parts of 20 plain nodes or more, `unpathed` where the level built no navigation round it). **ME3's first hours need the double
  A:** the prologue, Mars and Menae have 18 places only a vault (6: Earth 1, Mars 5) or a climb-up (12: Earth 3, Menae 9)
  crosses, the first at the prologue's climb-up tutorial (`BioD_ProEar_200`); besides 7 ladders (covered by the grip and the
  dip), 6 gap jumps (ME3's own A, `TryStandingJump`, reaches the game: nothing to build) and 7 drops (the AI's jump-down nodes;
  the player walks off). The Citadel's first visit has no AI navigation and nothing to cross. ME3's double A is opt-in and asks
  only a ladder or a vault, never a climb (`Le3Traversal::Tick`), with no step to the slot and no vault or climb cue. The Kismet
  checks: the cover tutorials' `SFXSeqAct_IsPawnInCover` (4) and `SFXSeqCond_IsInCover` (3 of the player's) are ScriptedCover's;
  `SFXSeqAct_ForcePlayerIntoCover` (11) calls `AcquireCover` itself (refused for the VR player since lane BETA5, `game/ScriptedCover`; [verify on ME3]) and blocks
  nothing; the Mars cafeteria's `SFXSeqEvt_PerformedMeleeOverCover` can't fire in VR, but the same glass breaks by shots (the
  level's `Shoot_Glass_Hint`) before a required vault; no node waits for a roll, a sprint or a mantle. **Recommended (the owner's
  yes wanted): the double A on by default on ME3 as on ME2, after a lane adds the climb choice, ME2's step (`StepWalk`) and cue
  on ME3 and leaves ladders to the grip, and B3's run-through crosses the 18 places** (research/81 sections 9.5 and 9.6). An
  "optional" verdict is no proof: ME2's Freedom's Progress barrier, required in the headset, is optional by the AI's graph.
- **Lane BETA7 (2026-11-27, offline; research/81 sections 9.5 and 9.8):** ME3's double A got ME2's pieces, **off by default**
  until a run crosses the 18 places. The slot is the game's own `FindCover(bWideCheck)` answer (the slot ME3's mantle and climb
  actions anchor on), else the cover list's nearest that vaults or climbs (`vr::traversal::PickSlot`); the game is asked in its
  own order (`TryCoverAction`, read from the script: `CanPerformClimb` first, then the mantle's `CanPerformMantleSlow` through the
  mantle action's own `CanDoCustomAction(31)`, so no mod-owned `MantleInfo` with engine arrays; `vr::traversal::ChooseCoverMove`),
  `CanPerformClimb` with ME2's out-of-cover one-call writes (`m_bCanMantleOutsideOfCover`, the stick forward, the head's facing:
  `game/OneCallWrites.hpp`), the commit `ClimbCover` (33) or `MantleCover` (31) with the pawn turned to the slot; the step
  (`StepWalk` unchanged, ME3's stick written after `BioPlayerInput.PlayerInput`, the admission every 0.05 s) and the cue (ME2's,
  `plugin/TraversalCue` unchanged); a double A next to a ladder leaves it to the grip (`vr::traversal::DecideDoubleTap`; with
  `climb = use` the old `TryUseLadder`). The end of every ME3 move is logged now. The default's flip is one line,
  `kDoubleTapByDefault` in `game/Le3Traversal.hpp` (research/81 section 9.5); the run is `tools/le2-halcyon-run/me3-crossings.ps1`
  (the places from the player's own `--nav-graph` scan: 18 on the installed game, plus the 7 ladders by grip with `-Ladders`).
  The owner's answers of 2026-11-27 (research/81 section 9.8.6): the double A with the gun held, as ME2's (the grips let through in
  `AllowTraversalGesture`, ME3 builds only; landed), and the controller guide's line for it on the sequels in the flip's landing.
  ME1's and ME2's compiled code unchanged but for the new core functions (research/81 section 9.8.3). Not run in a game.
- **Lane BETA8 (2026-11-27/28, the fake headset; research/81 section 9.9):** the crossing run. Three faults found and fixed in
  `game/Le3Traversal.cpp`: the step didn't move ME3's combat pawn (it now writes `PlayerInput.aForward`/`aStrafe` in the pawn's
  frame), the climb's commit found no slot after the mantle's ask had anchored the pawn (the ask puts the anchor back, the climb
  clears a valid one), and a vault slot `FindCover` doesn't find (the pawn anchored on the cover list's slot marker for the ask).
  **Crossed: every place the fixture reaches in its mission's state, 9 of the 18** (Earth 4 of 4, also from 1.2 m and with a
  pistol held; Mars 4, Mars' parking both ways and with a pistol held; Menae's first climb, also with a pistol held), by the step
  where the game admits nothing from 0.6 m. Not reached: Mars' gondola (the cable car's cover and landing are its script's: with
  the cover switched on by hand the vault is admitted but `MantleCover` begins nothing, the car not docked), Menae's other 8 (put
  there, Shepard died; **all 8 crossed on 2026-12-24** from the mission saves, `-FromSaves`: 17 of 18). **The default flipped** (`kDoubleTapByDefault = true`) and checked as shipped on Mars and Menae; the
  controller guide's A line names it on ME2 and ME3. Ladders: 3 of 7 by grip (one refused by the tutorial's state, the rest not
  reached). Left: the headset check (notes/headset-checklist.md), the unreached places in play (the gondola with the car docked).
  The owner kept the default on with the gondola open (2026-11-28, "Open owner questions").
- **Lives in:** `core/vr/Traversal`, `game/Traversal` (settings, commands, dispatch), `game/Le2Traversal.cpp` (ME2's
  observer since 2026-11-16), `game/Le3Traversal.cpp`, `plugin/TraversalCue`.
- **Left:** ~~ME2's block moves to `game/Le2Traversal.cpp`~~ done 2026-11-16 (GF2, ledger Forks 4 step 1); both observers
  on `ActionLifecycle` (steps 2 and 3); the admission stays per game. **ME2:** the owner's choices
  ([question 3](#open-owner-questions)); its first two taken 2026-11-18 (lane CV2, research/le2-traversal.md "The vault
  Freedom's Progress requires": a barrier the mission requires couldn't be crossed): the game asked with the head's facing
  (the pawn turned to the slot at the commit; `[Traversal] facing = head`) and with the weapon away as if drawn
  (`[Traversal] holstered = 1`); the third ("C", 2026-11-19, lane RLD: research/le2-traversal.md "The step to the vault"): the
  cue on by default and a double A within 1.5 m and 60 degrees steps Shepard to the slot by the game's own walk, then vaults
  (the shared rules `vr::traversal::StepWalk`, ME2's adapter in `Le2Traversal.cpp`; ME3's requests have no step yet: its double
  tap is an opt-in, and its ladder cue shows only with it); seen on the owner's barrier (`CoverLink_5` slot 1) from 1.2 m and 45
  degrees, three of three. The two-handed hold vaults since 2026-11-16 (rule 8: the weapon's zoom cleared for
  the admission's one call; research/le2-traversal.md "The two-handed hold"); letting go of the support grip mid-move is
  sloppy (arm IK in third person for 0.7 s): the hold is kept. Arm IK across the move and the floor lock through it are done (T21): three
  vaults with every tick's wrists within 0.15 m of the controllers and no third-person frame, the eye riding the game's
  camera until it settles (research/le2-traversal.md "The floor lock through the vault"). ME3's moves reach the same hold
  through `traversal::Moving()`'s LE3 branch (not seen in a game); any other root-motion move must set
  `PawnSample::traversalMove` too. **ME3:** ladders need a lifecycle of their own (the shared kinds are None, Vault,
  ClimbUp); a stable horizon and camera hand-back; no traversal in authored seated scenes (rule 10); every gesture is
  opt-in until seen.
- **Ladders, ME1's mount and fall, the hands against rungs and ledges:** one system over this entry's core, T57 (research/81).
- **Closes when:** `tools/le2-halcyon-run/vault.ps1` still vaults three times on ME2 after the move, and an ME3 fixture
  shows a ladder, a vault and an evade each start, end and hand the camera back. ME3's double A on by default (the owner, 2026-11-27) when
  `me3-crossings.ps1` crosses the 18 places of its first hours (research/81 section 9.8.5).
- **Waits for:** T05's ME3 fixtures. **Who:** GF (the observers); C4 (the arm IK, the floor lock, the two-handed hold).

#### T34 Melee by gesture [G43; Forks 12]
- **State:** LE1 headset · LE2 headset · LE3 verify
- **Lives in:** since 2026-11-17 (lane MEL; research/20 "The trilogy's one path") one path for the three games:
  `core/ik/Melee` (`ik::melee::Gestures`, the one gesture core over `core/ik/Throwing`'s swing: rules `Physical`, ME1's two
  detectors exactly, and `Staged`, ME3's rules with the heavy chamber), `game/Melee` (the one dispatcher, `Strike`,
  with ME1's order of reasons, `RouteMelee` and `MeleeWait`, over each game's adapter: ME1 `TryMelee`/`ActivatePower
  (Pistol_Whip)`, ME2 `TryMelee` and the held weapon's `MeleePowerName`, ME3 its native admission and `TryMelee`/
  `TryHeavyMelee`). `game/Throwables` only feeds ME1's strokes in its body frame (grenades are n/a on the sequels).
- **The owner (2026-11-17):** B on ME2 and ME3 works as on ME1: squad placement (hold B, the arc; a double B regroups), never
  the game's melee on foot; melee is ME1's fist gesture. `melee::AdjustPad` keeps B from the game on foot in VR on every game
  (`[Throwables] meleeButton = 0`); squad placement stands down only while B really reaches the game (`BIsGameButton`).
- **Seen 2026-11-17 by script:** ME1 unchanged at the same pose (the same melee answers, `reflect` count, `hostView` and pixels);
  ME2 on Save 4: a strike with the pistol out hit a drone, either hand's replayed stroke reaches `TryMelee`, B never reaches
  the game's melee (a call trace, with its canary), placement unchanged. **ME2 has no punch with the weapon away, forced by the
  game:** holstered, its pawn holds no weapon and its melee is the held weapon's; the fist is refused by name (ME1's punch
  would need a draw, which only holsters do).
- **ME3's stroke melee on by default (the owner, 2026-11-17, "All recommendations"; lane DEF2):** its requests and gestures
  switches start on (`[Throwables] melee = 0` the off switch, as on ME1 and ME2; `melee: ME3's stroke melee on by default`
  at start, `mevr melee` says `requests true; gestures true`, seen on Save 31); the heavy "chamber and strike" stays opt-in
  until [question 7](#open-owner-questions). ME1's and ME2's builds of `Mod.cpp` and `Melee.cpp` preprocess to the same text.
- **Left:** ME1 and ME2: the feel in a headset (the checklist). **ME3:** its light, heavy and
  B checks wait for the combat save (research/le3-combat-fixtures.md "Melee on the first combat save"); all six class heavy
  actions, the storm variants and the cover and Atlas cases are separate contexts (research/le3-melee-audit.md). ME2's and
  ME3's `LeaveWorld` on B (outside combat, the level's own "leave" events) is the top bar's Leave since lane LV (2026-11-17,
  [question 16](#open-owner-questions), research/28 "Leave"), shown only where a level's leave event would act.
- **ME3's action cameras first person (lane BETA13, 2026-11-28, [research/95](../research/95-action-cameras-focus-thespian.md)
  section 1; the owner's answer of 2026-11-18: a roll, a melee, a hit reaction and a cover entry stay first person):** Halcyon
  ME3's first-person table had no state for `SFXCameraMode_Melee`, `_HitReaction`, `_Roll` or `_EnterCover`, so each put the view
  110-150 units behind Shepard (all hook the `Camera` bone: Melee's Offset (80, -44, 15), HitReaction's (120, -44, 15)) for
  0.5-0.6 s a stroke and 1.2-2.2 s a knockback; lane AU2 had already held the eye's height (the floor lock, view level, the turn,
  no shakes). Now each has its own row (`engine_probe.cpp` `g_fpDefs`, after the saved ones) and takes the explore eye from its
  hook (`MevrSeams::ConstantFpEye` with `vr::IsActionCamera`), and the blend into one gets ME1's correction of its stored offset
  (`MevrSeams::InterpolateDestinationWritten`, ME3's reads; each knockback's HitReaction camera is a new object). Measured on the
  combat fixture: the melee (`TryMelee`, `RifleMeleeOne` at a trooper 0.6-1.6 m away) and the knockback (`mevr knockdown start
  95`, 91) keep the camera 35 ahead and 55 above the pawn, as Combat; the eye 1.7526 m throughout. Not reached by script: a
  cover entry (VR refuses the snapping; no slot found with it allowed), a roll (A's roll refused in VR). The Atlas stays the
  game's (T35). ME2 has no such camera (its Save 4 trace unchanged). **The knockback's slide (the owner, 2026-11-28, "your
  assumptions"):** the view moves with Shepard as he is knocked back (about 1.8 m over 1.4 s, under the existing dip), the
  motion the old third-person camera followed; kept, not held in place.
- **ME3's fist: the instant strike and the hand's look (the owner, 2026-12-03; research/le3-melee-audit.md "The instant
  strike"):** the fist with the weapon away no longer plays the heavy melee's lunge and swing: action 58 starts, its own
  `MeleeImpact` lands at once, the game's instant interrupt ends it (`[Throwables] meleeInstant`). The right fist shows the
  biotic hand (Adept, Vanguard) or an omni-blade (the others) and flares at the strike (`meleeHandLook`; docs/systems/weapons.md).
  Built offline (build-trilogy, build-mono, the tests); **not yet run in the game**: the impact's damage and the interrupt's clean
  end wait for the combat fixture (`mevr melee punch` after `mevr weapon away`, the log's `instant strike` line), the look for
  the headset. The gun's melee (either hand, weapon drawn) lands the same way since the same day (the light action's own
  `MeleeImpact`, then the interrupt), and a strike that landed on an enemy in reach pulses the hit's thump (`HitThump`) in the
  striking hand at once; same state: built, not run in the game.
- **Closes when:** one deliberate stroke makes one native request with its admission, impact and recovery seen, per game.
- **Waits for:** the headset (ME1, ME2); T05's ME3 combat fixture and question 7 (ME3's heavy melee). **Who:** MEL
  (2026-11-17); ME3's default, DEF2 (2026-11-17); ME3's action cameras, BETA13 (2026-11-28).

#### T35 Vehicles: the Mako, the Hammerhead, the Atlas [G44]
- **State:** LE1 done · LE2 Firewalker `BioD_N7DriveBy` cockpit packaged, remaining Hammerhead maps pending · LE3 mounted guns built (first person, the grips, the body kept, the hands on the handles, A never walks; fake headset) · the Atlas's arms on the player's hands, hand aim and the left-hand swing built (fake headset; the headset left)
- **The default is the chase camera** (the owner, 2026-11-28: "I haven't manually tested the hammerhead yet, vehicles may need
  to default to 3rd person driving (mako excluded)"): `[Experimental] HammerheadFirstPerson` 0 without the key
  (`plugin/HalcyonLe2.cpp`, the menu's `hh_cockpit` in `plugin/MainMenuSettings.cpp`); the cockpit is the menu's row. The
  Skycar prototype was already 0 (`SkycarFirstPerson`); ME3's Atlas keeps the game's camera; the Mako stays first person.
- **The Hammerhead's live display** (2026-12-16, the owner chose the Mako V2's zoom): R3 steps a gun-camera picture along the
  cannon's aim over the windshield (30, 12, 5 degrees, off), driving otherwise see-through. v057 (2026-12-21, the owner asked
  for more height and the V2's digital look): a screen from the roof's edge down over the dash, the V2's blue film, scanlines,
  brackets, `FWD OPTIC` and the field's readout; seen on the fake headset. v058 (2026-12-21, the owner chose the blend): the
  overhead display and the seated body in front of the picture, a bezel with a header strip, and the screen's blue light on
  the roof, the dash and the walls fading with the zoom; seen on the fake headset. `tools/hammerhead/scope`, `game/HammerheadScope`,
  Setup's `Scope.delta` then `Screen.delta`; [mako.md](systems/mako.md#the-hammerheads-gun-camera-zoom).
- **LE2 coverage:** MEVR Setup applies the v058 cockpit (v055 plus the scope screen, its bezel and light) to `BioD_N7DriveBy` during Install or Repair. The seated camera, display sweep, squad workstations and Mako-style HOTAS are available on the fitted pawn. The cockpit visuals were checked in-game with a simulated headset. Physical-headset driving and the other Firewalker and Overlord maps remain open.
- The Hammerhead driver uses the Mako seated IK on Shepard’s equipped body. The modeled footrests anchor the ankles, and the HOTAS and hand solver share grip locations. Registration tests passed at eye trims of −24, 0 and +24 cm. In-game driver fit remains open.
- **Skycar chase:** The local prototype uses Mako V1’s seated driver IK and turns the holographic grips with the steering input. Both hands engaged and released in the native replay. Physical-headset fit, accelerator and brake bindings, and Liara’s lip sync remain open. [LE2 Skycar chase research](le2-skycar-research.md)
- **Lives in:** `game/Mako*`, `game/Cockpit*`, `core/vr/MakoControls`, `core/vr/CockpitPanel`; ME3's mounted guns `game/MountedGun`, `core/vr/GunGrips`, `core/vr/GunSeat`; the held-handle mechanism `core/ik/HandleHold` (shared with the Mako).
- Additional Hammerhead missions need their placed vehicles fitted and checked in game. They can reuse the Mako control geometry and panel code. ME3's Atlas and mounted guns need a safe fallback so they can't enter Shepard's input path, which is part of ME3's campaign pass (T52).
- **ME3 by script** (2026-12-21, [research/135](../research/135-me3-mission-saves.md)): `tools/mission-saves.py` writes a save at
  every checkpoint of a mission and lists every mounted gun and player Atlas; `atlas-use.ps1` and `mounted-gun-use.ps1` play them.
  Loaded in the game across the missions (its section 6). The tower gun fires from its grips.
- **The Atlas on the hands** (2026-12-23, `game/AtlasArms`, `core/ik/MechArms`; the owner's yes of 2026-12-22): the cannon
  follows the right hand and shoots where it points, the ring on it; the claw follows the left, closed by the grip; a left-hand
  stroke is the game's melee; the rocket fires again (LT was LB) and follows the hand. docs/systems/mako.md
  "ME3's Atlas", research/135 section 4. Left: the headset, a fight, the hangar's Atlases, Leviathan's two mechs (other
  classes: the arms stand down there).
- **Rannoch's targeting laser** (2026-12-23, `game/TargetLaser`; the owner: "make sure that works (and probably make it a little
  easier for VR for difficulty)"): the hand aims it, it stays in the hand, the target is wider and the Reaper's beam turns slower.
  docs/systems/weapons.md "ME3's targeting laser", [research/136](../research/136-me3-reaper-laser.md). Left: the headset.
- **Where they are** (2026-11-25, [research/90](../research/90-sequel-vehicles-and-mounted-weapons.md), a census of the game
  files): ME3's mounted guns (game mode 1, `SFXVehicle_MountedGun`) in 9 static places and 2 moving ones (Priority: Rannoch's
  chase, the Rannoch N7 shuttle), the player's Atlas (Cerberus HQ's hangar, Grissom Academy's dock bay) and Leviathan's
  surface and diving Atlas, Rannoch's targeting laser; ME2's Hammerhead (Firewalker 6 levels, Overlord 3), Shadow Broker's
  taxi chase (a possessed hover taxi), Arrival's LOKI possession and Tuchanka's shooting minigame. ME3's London Mako is a
  scripted set piece, not a player turret. The note gives each level's package and script, the shared pieces, three owner
  questions and the order for lanes.
- **ME3's mounted guns, first run** (lane T35, 2026-11-25, [research/le3-mounted-guns.md](../research/le3-mounted-guns.md)):
  reached by script (`tools/le2-halcyon-run/mounted-gun.ps1`: `BioP_GthN7a` by console, the gun's chunk streamed with `mevr
  mountgun stream`, the gun's own `Used`); game mode 1, the gun the pawn, the game's third-person gun camera in stereo; every
  on-foot system stood down. **Fixed (the safe fallback):** the crosshair was hidden with no ring in its place in a seat; the
  sequels' host now hides it there only while the hand reticle is drawn (ME2's Hammerhead and ME3's Atlas take the same rule,
  not run). **Prototype, off** (`[MountedGun] handAim`, `vignette`; `core/vr/GunSeat`, `game/MountedGun`): the right hand's ray
  aims the shots and turns the gun model, the view stays the game's; measured working on the fake headset. **Left:** the owner's
  questions (the view, the aim, the left trigger, rail rides; the note's section 6), the rail rides as their scripts play them,
  ME3's vignette (never drawn on ME3, on foot either), the headset.
- **The owner's direction (2026-11-25):** every mounted gun, the moving ones included, is a first-person experience where the
  player physically operates the turret: eyes at the gun, no authored Shepard, the gun swung by the hands on its grips.
  **Refined the same day** (research/le3-mounted-guns.md section 12): VR-native, not a mode the player is moved into: walk up to
  an unmanned gun, close both hands on its grips and it is yours at once, the view staying where your head is; the seat
  placement only where the player didn't walk up (A from further away, the scripted moving guns).
- **Built, on by default** (lane T35FP, 2026-11-25, research/le3-mounted-guns.md sections 7-10; `core/vr/GunGrips` shared and
  unit-tested, `game/MountedGun` ME3's adapter; `[MountedGun] firstPerson`, `grips`, `hideBody`): once the enter animation settles
  the view stands 35 cm behind the gun's own grip sockets at the player's eye height over the gunner's floor, carried by a moving
  base (`Camera.UpdateCamera` writes the POV); Shepard's meshes hidden; a grip squeeze at a grip takes it and the held grips swing
  the gun about its look-at bone (clamped to the game's `YawClamp`/`MaxPitchAngle`); a holding hand's trigger fires along the
  barrel; the ring on the barrel; a kick and a pulse per shot. Seen on the fake headset at the Rannoch N7 tower gun and the
  shuttle gun with replayed hands (swing, fire from the left trigger, let go: the gun stays), and the Priority: Rannoch chase's
  Geth gun reached by its own Kismet possession (15 m/s, first person taken). **ME3's comfort vignette fixed** (`game/Le3Traversal`
  zeroed it every tick; research/le3-mounted-guns.md section 9). **Left:** the owner's detail options (section 10: hands on the
  grips, the pad's RT, reload, dismount, the vignette on the rides), the chase through to its end, the headset.
- **Walk up and grip, built, on by default** (lane T35GRIP, 2026-11-25, research/le3-mounted-guns.md section 12; `core/vr/GunGrips`
  `WalkUp`, `Grips::Adopt`, `LeaveTimer`, `HandBack`, `CameraForEye`/`HoldSeat`, unit-tested; `[MountedGun] grabToMan`,
  `releaseLeaves`, `releaseLeaveS`, `grabRoute`): on foot both hands squeezed at an unmanned gun's two grips man it through the
  gun's own `TryToDrive` (A's route's last step, the enter animation skipped) the same tick, the view held where the head was (the
  floor lock's correction carried into the vehicle's view), the hands holding the grips from where they are; both let go 0.5 s
  leaves through its own `DriverLeave(false)` where `bAllowedToLeave`, and Shepard is placed under the held view before it is let
  go. The grips now yaw about the gun's `Shield` bone (the `Gun` bone orbits it 10.7 cm out). Seen on the fake headset at the
  Rannoch N7 tower gun with replayed hands (`mounted-gun.ps1 -NoEnter`, `mevr mountgun near`): the eye images 0 px apart across
  the grab, the swing, the leave and the hand-back. Section 8's seat stays for A from further away and the scripted moving
  guns. **Left:** the owner's yes to letting go leaving and to `drive` (section 12.4), arms on the grips (option A2), the headset.
- **The body never leaves, built, on by default** (lane T35BODY, 2026-11-25, the owner's third direction; research/le3-mounted-guns.md
  section 13; `core/vr/GunGrips` `DecideBody`/`ShutDownHandBack`, unit-tested; `game/ViewAnchor`'s gun body seam, ME3 only;
  `[MountedGun] body`, `bodyApartM`, `bodyRebase`, `drivingPose`): the gun is still possessed as the game does (its fire, HUD, Kismet
  and damage effect are its possession), and Shepard, its driver, is the player's body as on foot: game/ArmIk poses him in the seat's
  view (arm IK to the controllers, body follow, legs, body scale, fingers, hand contact), his AnimTree's 'Driving' blend kept at
  the on-foot tree, based on the gun actor instead of its turning `Socket_Synch`. Letting go of both grips shuts the turret down:
  the game's own forced exit `DriverLeave(true)` after the `bAllowedToLeave` check, its exit animation (custom action 14, started by
  `PlaceExitingDriver`) ended as it starts, Shepard where he stood, the view released once the game's camera stands under it. Seen on
  the fake headset at the Rannoch N7 tower gun (`mounted-gun-body.ps1`): bones 0.02-0.08 cm across the grab and 1.0 cm across the
  shut-down (less the eyes' motion), the 'Driving' weight 0 all the while, the arms on the grips in the eye images. **Left:** A from
  afar still plays the game's enter animation (section 13.5), the moving guns with the body, the headset.
- **The owner's answers, built, on by default** (lane T35HANDS, 2026-11-25; research/le3-mounted-guns.md section 14;
  `core/ik/HandleHold` shared with ME1's Mako controls and `fistOnGrip`, `core/vr/GunGrips` `DecideUse`, unit-tested; `[MountedGun]
  handsOnHandles`, `handleBlendS`, `handleAxis`, `useFromAfar`, `useReachM`): a hand on a grip is drawn closed on it as on the Mako's
  controls (the fist's middle on the handle, the hand onto the grip socket's axis, the fingers closed), eased on and off over 0.25 s,
  wherever the controller is; the drawn gun now turns with the hands (the player's look-at covers had frozen the gun's own look-at
  controls while manned: `game/PoseCovers` takes the gun's driver). The game's A never walks Shepard: its `Used` (from script,
  `ActivateUseModule`) has the walk it starts ended at once, then within 0.9 m of the grips the gun is manned where he stands
  (`TryToDrive`, the walk-up's way), further the refusal buzz; `useFromAfar = 1` keeps the old walk. The rifle hidden while manned
  and the one thump at the shut-down: the owner's yes. Seen on the fake headset at the Rannoch N7 tower gun: the drawn fists 0.0 cm
  (median, p95 0.4, max 0.7) from the drawn grips through the swing, the body 0.04-0.05 cm across the grab, the glide under 1 cm a
  tick, the eyes 0.0 cm; A from 1.0 and 2.3 m refused with Shepard unmoved, A within reach manned in place. **Left:** the moving
  guns' hands and bodies, the headset.
- **The moving guns keep the player** (2026-11-25, the owner: "for moving shuttle scenes we would expect to not be able to leave";
  research/le3-mounted-guns.md section 15; `core/vr/GunGrips` `KeepsPlayer`, unit-tested): a gun with `bAllowedToLeave` 0, or
  hard-attached to a base that isn't static, or measured moving, is never shut down by letting go: the hands off it, it idles (no
  fire, held where it points) and the player stays on it until the level takes him off. **Rannoch's chase ridden with the hands**
  (2026-12-24, fake headset, section 17): both grips taken mid-ride, held, turned and fired; its end now gives the view to Legion's
  scene at once (it was held at the gun's place for 4.9 s). **Left:** the N7 shuttle's own ride, the headset.
- **Drift, an early test** (2026-11-25, the owner: other mods' stationary turrets drift; research/le3-mounted-guns.md section 16;
  `tools/le2-halcyon-run/mounted-gun-drift.ps1`, `tools/gun-drift.py`): none at the Rannoch tower gun on the fake headset: hands
  still 86 s, the head alone turning and leaning, 15 sweeps, 6 regrabs and 64 s idle all left the aim within 0.06 degrees and the
  eyes and fists within 0.01 cm. **Left:** real tracking in the headset, the moving guns.

#### T36 The game's pause without window focus [G45]
- **State:** LE1 done · LE2 done (fake headset) · LE3 done (fake headset) (lane BETA13, 2026-11-28)
  Before: LE1 done · LE2 check first · LE3 build (audit 2026-11-27)
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME3 stops animating
  skeletal meshes without window focus (0 `UpdateSkelPose` calls; research/57 section 10 "Not done"): `game/FocusPause` is
  needed there; ME2 is still to check.
- **Lives in:** `game/FocusPause`.
- **Ported, every game (lane BETA13, 2026-11-28, [research/95](../research/95-action-cameras-focus-thespian.md) section 2):** ME2's
  and ME3's `BioWorldInfo.Tick` pause exactly as ME1's (read from the installed SFXGame.pcc: without focus, `m_bAllowBrowserWheel`
  and a game mode that `CanPause`, `m_bPausedByFocusLoss` and `bPlayersOnly`; ME3 through `PauseGame(TRUE)`, whose body sets
  `bPlayersOnly`), so ME1's handler runs on the three with its key and default (`[Game] pauseUnfocused = 0`: it runs on); the
  sequels' handles are every game's, ReflectCheck `CheckFocusPause`. "Focus" is the game thread's keyboard focus (the native
  `HasFocus`), not the foreground window. Check: `mevr focus` (state), `mevr focus lose <s>` (the game's own windows lose the
  focus for a while), `mevr focus pause keep|undo|auto`. **ME3 measured** at Firebase Dagger: the game's pause kept, 0
  `UpdateSkelPose` calls per 5 s without focus (3,410 with it); undone, 3,411-3,420 without focus. **ME2 measured** on Save 4:
  kept, 1,190 and 1,078 (only the player's mesh ticks; 3,542 focused); undone, 3,519-3,588. ME1's compiled code unchanged
  (its preprocessed sources equal main's but for an unused declaration).
- **Left:** a real alt-tab and the headset's dashboard in a headset. **Who:** BETA13.

### Menus and the game's UI

#### T37 Our main menu, its pause, and the way into the game's menus [G19, G20, G21]
- **State:** LE1 done · LE2 verify · LE3 build
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME2's menu and Leave seen,
  its Holster button never pressed; ME3's menu and pages seen, its pause unseen, and its Holster button still greyed ("Not on
  ME3 yet", `assets/menu/main.rml`) though `le3PutAway` has been the default since 2026-11-18.
- **Lives in:** `plugin/MainMenu`, `plugin/MainMenuSettings`, `src/plugin/menu`, `assets/menu`, `game/MenuPause`,
  `game/GameMenuRequest`.
- **Done, ME2 and ME3 (lane LV, 2026-11-17; question 16):** a third top-bar entry, **Leave**: the level's own way out
  (`SFXGameModeBase.LeaveWorld`, what their B tap called on foot), shown only on foot, out of combat and with an armed
  `SFXSeqEvt_LeaveWorld` loaded (HostServices v44 `setGameMenuOffers`; `vr::game_menu::LeaveOffer`, unit-tested); never on
  ME1 (research/28 "Leave"). Seen on the fake headset: hidden on ME2's Save 4 and the Normandy (no event) and during
  `BioP_N7Mine`'s squad selection; offered there on foot, pressed: `LeaveWorld` called and the level's event triggered. ME1 at
  the same pose identical (the open menu's layer included). Left: ME3's in a Citadel DLC level (no save reaches one).
- **Done, every game (lane SET, 2026-11-18; research/25 section 20; the owner: "Yes, share them"):** one settings file for the
  three games, `%LOCALAPPDATA%\MEVR\settings.ini` (`core/vr/SettingsKeys`, `core/vr/SettingsFile`): a row's change in any game's
  menu reaches the three; the keys a rule keeps per game (`PerGame`: the performance levers, `[Debug]`, the first-start and
  first-run markers, `[Body.Shepard]`, `[Arms]`, the calibration's settings, paths) go to `[<section>.<GAME>]`. The first launch
  makes it from ME1's `ASI\LE1MEVR.ini`, takes ME2's and ME3's in (a value that differs stays that game's own, logged), marks
  the old files; a key changed later in a game's old file applies to that game. Unit-tested (every key of an ME1 file reads
  back the same); **left:** the first launch on the owner's files (its `settings:` lines), a menu change in ME2 seen in ME1 and
  ME3, on the fake headset or in the headset (notes/headset-checklist.md); the owner's question on the 7 values ME2 keeps
  (Open owner questions).
- **The Holster button is off the top bar on every game since 2026-11-28** (the owner: "for holstering weapons, the player
  would just need to let go, it wouldn't need it's own button" and "Holster should come off all 3"): `assets/menu/main.rml`;
  the request behind it stays for `mevr omni holster`.
- **Left, ME3:** the pause (`BioWorldInfo.PauseGame`) has no in-game result. **Who:** nobody yet.

#### T38 The omni-tool: the rail, the wrist tap, the gauntlet [G22]
- **State:** LE1 done · LE2 headset · LE3 headset
- **Lives in:** `plugin/OmniToolRail`, `plugin/RailArt`, `game/OmniTool`, `game/GameArt`.
- **Done, ME3 (lane OM, 2026-11-16):** the gauntlet is ME3's own client effect on Shepard's forearm; the rail in ME3's
  Mission Computer colours; the entries switch pages and Close returns to gameplay (B and its release). ME3's own frames,
  tabs and fonts are not read (bitmap fills, a font library that isn't a live object): research/le3-native-gui.md "The
  omni-tool on ME3".
- **Done, ME3 (lane OM2, 2026-11-16):** a replayed wrist tap and a fingertip press on the rail's Squad opened the Mission
  Computer and its squad record.
- **Done, ME3 (lane FX3, 2026-11-17):** the display the wrist screens project from is the player's own live `OmniHand_Loop`
  (a pooled, stopped or squadmate's one was taken before); `Stop`'s `bAllowCooldown` has its ReflectCheck row.
- **Done, ME3 (lane OMX, 2026-11-17):** Close leaves every screen the rail opens. Lane CTL's `mevr omni close` from the area
  map stayed in the Mission Computer: the map's B release starts its close animation and each B restarted it, so the map
  gave way only after the last of 8 back-outs. A back-out on ME3 now gives each screen one B and waits for the next screen
  (`vr::game_menu::StepBackOut`, unit-tested; ME1 and ME2 keep their tick rule, LE1's object code identical). Checked on
  Save 31 from the map, squad record, journal, Mission Computer, Codex (no page: the Mission Computer) and Equipment (none),
  the page switches, and after the game's own Start and `ShowAreaMap` (research/le3-native-gui.md "Close from the area
  map").
- **Done, ME3 (lane OMN1, 2026-11-26; the owner's report: the tap never opened the rail on ME3):** the tap's target and fingertip
  were the controllers' on ME3 (the mod's HUD pieces stood down there, so Shepard's arms never reached the host; the owner's
  reaches stopped 4.6-4.7 cm short of the 4 cm). `game/HudPieces` now publishes the arms and the gun's state on ME3 and the LE3
  host serves `setHudPieces` (no crops: `caps.hudPieces` stays false); a replayed tap on the drawn forearm opened and closed the
  rail on Save 31, as on ME2 (Save 36). Also: at the owner's near-square render size the GUI mode's narrow FOV read as a
  cinematic and every wrist screen stood over a flat CINEMATIC_MONO frame; a `[MEVR]` line in me2_xr.cpp drops `cine` while a
  screen of ours owns the GUI mode (research/57 section 10).
- **Left, ME3:** the headset look and the tap in the owner's hands (notes/headset-checklist.md "ME3's wrist tap"); Holster on our
  menu's top bar (G21, greyed until lane WP's ME3 holster call).
- **Who:** lane OM, OM2, OMX, OMN1.

#### T39 The game's screens in the room and on the wrist, the pointer, the minigames [G23, G26, G24]
- **State:** LE1 done · LE2 build · LE3 build
- **Lane BETA5 (2026-11-27, research/le2-tutorial-gates.md "B6: ME2's bypass takes the left stick"):** GuiKey reaches ME2's `BioSkillGame_Bypass_PCHandler`, which takes only the left stick's axes (its PC movie's mouse is Scaleform's own, untouched by GuiKey); a replayed left stick and A reach it natively: the sticks are the fallback. The fingertip needs the pointer turned into the handler's stick input; not built.
- **Lane BETA6 (2026-11-27, research/le2-tutorial-gates.md "Lane BETA6"):** the sticks and A (the beta's route, the owner's
  answer of 2026-11-27) play ME2's bypass on Save 4: the replayed left stick reached `BioSkillGame_Bypass_Handler.HandleInputEvent`
  219 times in one run, A started it (`ExIntStartGame`: the circuit board with its selector ring), the game ran to its own
  end (`OnFailure` when its timer ran out: the pairs were not matched, a script can't read the symbols in time). The
  pointer and the fingertip took no input from it (its PC movie's mouse is untouched), and the controller guide promises no
  fingertip there. Left: one bypass finished with the sticks and A, by the owner in the headset (notes/headset-checklist.md).
- **Lane BETA3 (2026-11-27, research/le2-tutorial-gates.md "B6"):** ME2's bypass opened by script on Save 4 (`mevr activate` of a `BioSeqAct_SkillGame_Bypass`) stands on the wrist; a replayed ray and trigger never moved the minigame movie's mouse (`mevr guimouse` (0, 0)). Not fixed.
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME2's world screens seen
  (2026-11-15); the sequels' own GUI tags (lockers, stores, research, minigames; AU1) unseen; **ME2's bypass and hacking by
  fingertip are broken in the headset** (the owner's 2026-11-18 run: 1,174 moves at the window's right edge, 0 clicks: beta
  blocker B6); the UI-world figure missing on both. ME3's OM2/OM3 screens seen.
- **Lives in:** `game/WorldUi`, `plugin/WorldUi`, `plugin/GamePointer`, `game/GuiCursor`, `core/vr/GuiEvents`,
  `game/UiWorldFigure`, `plugin/OmniPad`.
- **Done, ME3 (lane OM2, 2026-11-16):** `setWorldUi` served; the Mission Computer and the map on the wrist, War Assets in
  the room toward the War Terminal, the squad record (3D Shepard) on the native panel, the level behind ours (their UI world
  turned off while they stand), B and Close back to gameplay (research/le3-native-gui.md "The game's screens on ME3").
- **Done, ME3 (lane OM3, 2026-11-17):** the pointer's clicks take on world screens (ME3's movie mouse moved by
  `SFXGUIMovie.SendMouseEvent`, past the pad mode's mouse gate: a ray and a fingertip opened the Journal from the Mission
  Computer, War Assets' entries respond); Shepard's view on foot held at render time behind every screen of ours (ME1's hold,
  shared now: `plugin/WorldUi` `HoldViewBegin/End`, `MevrSeams::WorldViewHoldBegin/End`, `WorldViewHeld`), his head hidden
  and, for a screen in the room, his body (research/le3-native-gui.md "The movie's mouse and the view behind a screen").
- **Done, ME3 (lane FX3, 2026-11-17):** no calls on the old room's movies after a room change (every game's kept screens
  forgotten, each checked for its class before a call); a movie whose script asks for the UI world again is told again; the
  first state of an opening holds the view (every game) and ME3 keeps the last clean eyes through a reserved opening
  (`MevrSeams::WorldUiHoldFrame`, LE1's guard); the Atlas and injured Shepard hold no view on foot (research/le3-native-gui.md
  "Room changes, the UI world coming back, the first frame and the omni-tool's display"; seen on Save 31 but the Atlas). An opening the game starts itself
  still shows one MENU_MONO frame on ME3, as on ME1.
- **Built, ME2 and ME3 (lane AU1, 2026-11-18):** the sequels' own screens by their GUI libraries' tags (research/le2-menus.md
  "The sequels' own screens"): ME2's choice screen (research terminal, weapon lockers, stores, bonus power, the mission's
  completion) and ME3's in the room toward what was used (new `ChoiceGUI`); ME2's bypass and hacking minigames as ME1's
  `SkillGame` on the wrist, their whole stage; ME3's stores as ME1's shop, its weapon bench as ME1's equipment, its
  accomplishments, message boxes, private terminal, mail and elevator (new `Terminal`) in the room; ME1's crops kept to ME1's
  movies; ME3's flat panel at ME1's 1.4 m and 2.35 m (ME2's too since lane AU4, b7cd8eec: code and shipped ini, upstream's
  exact 1.6 m / 2.2 m moved once). Not run in the game: each tag's mode and anchor is [verify].
- **Left, ME2:** the squad member in the equipment screens (`UiWorldFigure`; built by lane BETA14 below) and the armour locker
  (`Personalization`, its Shepard the UI world's: built by lane BETA14, not reached); the game check of the screens above ([le2-validation-coverage.md](le2-validation-coverage.md)
  "Hacking and bypass": the minigames are other games than ME1's). **ME3:** the squad member (`UiWorldFigure`: built and seen
  by lane BETA14 below), the armour locker (built, not reached); the game check; the headset. ME3 has no bypass minigame.
- **Lane BETA12 (2026-11-28, research/57 section 11):** the UI-world figure and the armour locker **not ported**. ME1's figure
  rests on five LE1 native seams (the UI world's Tick, the capture's Umbra thunk, BeginRenderingViewFamily, the 2D probe's slot 8,
  the capture loop's scene swap), none found in the sequels' exes: a native lane of its own. A cheaper route is written there (the
  game's own UI-world render under the screen's UI on our room screen, the eyes held on the level). Seen on ME3 (Save 31): the
  squad record on Halcyon's native panel; ME3's locker screen (`mevr guimouse locker`, `ShowPersonalizationGUI`) opens nothing at
  the CIC (its movie loads with the cabin). ME2 not run (no Normandy save in the fixtures).
- **Lane BETA14 (2026-11-28, research/57 section 12):** the UI-world figure **built on both sequels by section 11's route**:
  a figure screen of ours (`ShowsFigure`: ME3's squad record and its loadout `WeaponSelect`, both sequels' armour locker
  `Personalization`, now ME1's `Inventory`) keeps asking for its UI world (`game/WorldUi` `KeepsUiWorld`, `[WorldUi] figure`),
  the renderer renders it flat (its menu render: one view from the game's camera, so a fixed picture that never swims) but
  shows no flat panel: it holds the last clean eyes and sends the UI to our panel (`MevrSeams::WorldUiFigure`,
  `WorldUiFigureFrame`), and the panel draws that frame behind the UI over the whole window at ME1's opacity
  (`plugin/UiWorldFigureSequel.cpp`, the sequels' adapter of `plugin/UiWorldFigure`). **Seen on ME3** (Save 31 and the
  BioP_SPDish fixture): the squad record in the room and on the wrist with Shepard behind its UI, a ray click on Pull took,
  B back to the Mission Computer and the level behind it; the mission's loadout in the room with Shepard's armour behind it
  (it needs no view on foot now: `CanPlaceWithView`'s figure exception). **Seen on ME2** (`Save_0036`, read only): its
  Mission Computer squad page (`CharacterRecord`, ME1's squad screen) in the room with Shepard behind it and the crew deck held
  around, B back with the deck live (only the shown page keeps its UI world: ME2 opens it hidden and full screen first). Both
  sequels' squad selections draw their squad into the movie itself: in the room as before, unchanged. The armour locker: not
  reached on either game (the cabin is behind the Normandy's elevator). Differs from ME1: the level around is frozen.
- **Closes when:** a replayed wrist tap opens the rail, an entry opens the game's screen on the wrist, a ray click and a
  fingertip press land where they point, and B returns to gameplay, on each sequel.
- **Waits for:** T02. **Who:** lane BETA14 (the figure).

#### T40 Using things: selection by gaze, the label at the object [G27]
- **State:** LE1 done · LE2 verify · LE3 verify
- **Lives in:** `engine/SelectionGaze`, `game/Interact`, `HudPieceLayers::Interaction`.
- **Left:** since 2026-11-16 (lane HU) ME2's gaze hooks its target search (`0xAC0530`, ME3's contract) and both sequels
  show the label at the object by default with a band measured per game (research/40 section 6). Left on both: A's use
  after a gaze pick in the same run, two usable objects in different head and body directions, a long name, the headset.
- **Closes when:** with two usable objects in different head and body directions, the label and A agree, per game.
- **Who:** HU (2026-11-16).

#### T41 HUD pieces: the wrist status and the gun's panel [G28]
- **State:** LE1 done · LE2 headset · LE3 headset (lane BETA12, 2026-11-28)
  Before: LE1 done · LE2 headset · LE3 build
- **Lane BETA12 (2026-11-28, research/41 "ME3's HUD pieces"):** ME3's pieces through the shared core: its own bands
  (`vr::hud_pieces::Layout::Me3`: the status x 452..828, the bottom 140..0; the weapon panel x 4..266, the bottom 120..6, measured
  on the combat fixture's HUD; ME3 anchors its bottom widgets to the frame's bottom as ME1's does), the LE3 host's
  `Caps::hudPieces` on, ME1's gun panel at the muzzle offset. **Seen on the combat fixture** (session
  `20261128-120702-088-LE3-beta12-me3`, a 2064x2208 frame, not the 3072x2216 one measured): `[MEVR-HUD] the player's status on
  the left wrist ... (728, 1982) 608x226 of 2064x2208 (the measured band)`, `the weapon panel on the gun ... (6, 2014) 423x185`;
  the crops whole (the shield arc and health segments; 210 spare, 30 in the magazine and the rifle's picture), updated after
  shots (180 / 26) and after 3 s without god (the shield arc half grey), the bands masked out of the panel. Left: the squad's
  portraits (unmeasured: a squad in the fixture faulted the game at the loadout, research/le3-combat-fixtures.md), the pistol's
  panel beside the slide, the headset. ME2's row still holds after the change (Save 4, session
  `20261128-122413-958-LE2-beta12-me2`, snapshot `2026-11-28_12-30-48-079`: Jacob's and Miranda's portraits on the wrist, the
  pistol's panel off the gun while it was raised to the eye, ME1's rule).
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME3's wrist and gun crops
  are missing; `setHudPieces` is served on ME3 since lane OMN1 (2026-11-26) for the wrist tap only (ledger G28).
- **Lives in:** `game/HudPieces`, `plugin/HudPieceLayers`, `core/vr/HudPieces`.
- **Left, ME3:** the squad's portraits on the wrist (a fixture with a squad), the headset. (Before lane BETA12: no crops;
  ME3's native wrist crop, me3-overall-goal-handoff.md L3-4.)
- **Who:** HU (2026-11-16), BETA12 (2026-11-28).

#### T42 The galaxy map and scanning [G25; Forks 3]
- **State:** LE1 build · LE2 verify · LE3 verify
- **Lives in:** `game/GalaxyProjector` (every game: the held view, the render hold, the stereo window), ME1's adapter
  `game/GalaxyMap`, `plugin/GalaxyHologram` (the window, the held view `HoldViewBegin/End`, `Holds`), `game/SceneCaptureRig`,
  `core/vr/GalaxyHologram`; the sequels' one flow `game/GalaxyProjectorFlow` with its adapters `game/Le2GalaxyCapture` (ME2)
  and `game/Le3GalaxyCapture` (ME3, + `Le3GalaxyRetention`; `Le3GalaxyProjector` is the read-only diagnostic).
- **Done 2026-11-17 (lane GX):** ME3 opens its map over the CIC's projector: the view held at Shepard's, the CIC in stereo,
  the map a stereo disc on the projector, its Flash UI on the panel there, X back to the room (galaxy-projector-handoff.md
  "2026-11-17"). ME1's `StepWindow` and the held view are the shared `galaxy_projector` code ME3 calls.
- **Done 2026-11-17 (lane GX3):** ME3's relay travel and arrival on the projector (the relay movie stays in mode 11: the
  window is drawn only over world frames now), the opening's cinematic held at Shepard's (no flat or wrong-camera frame: 0
  unheld main views in five openings), ME1's interlude rule for the map's mode changes, the retention re-armed after 20 s,
  the blue band (the projector's own lens flare) hidden with the hologram (galaxy-projector-handoff.md "GX3").
  Second run: the relay movie alone in the eyes, recenter inside the map keeps the hold, a reload in the map falls back to the
  flat native map until X (ME3 loads into the map's mode), the opening's 2.5 s measured as a Kismet delay (owner's choice).
- **Done 2026-11-17 (lane GX2):** ME2 the same, on the sequels' one flow (`game/GalaxyProjectorFlow`, ME2's adapter
  `game/Le2GalaxyCapture`): A at the console, the CIC in stereo, the map a stereo disc on the projector with its UI, X back
  to the room; the depth of field off near the projector (ME2's render thread faulted with it on); no pointer (the map's own
  controls); ME2's opt-in flat table retired (galaxy-projector-handoff.md "2026-11-17: ME2's").
- **Done 2026-11-17 (lane GX4):** ME3 on the sequels' one flow (its adapter about 55 lines; every GX3 rule is the flow's, so
  ME2 has them); ME1's opening-wait cut on both (the GalaxyMap sequence's own 2.5 s delay to 0.05 s in the CIC: ME3 opens in
  0.11 s, ME2 in 0.19 s, ME3's first map frame as shipped); ME3's room lease refreshed through the shorter opening (it ran out
  inside it); ME3 travel and arrival re-run on the flow; a reload in the map reported (the save loads with the CIC's art neither
  loaded nor requested: no projector, the flat panel until X); the opening's first cinematic frames held by a cue the host reads
  (built, not yet seen); ME2's map buttons found to be GUI events; `mevr galaxy capture tab-left|tab-right|opening-keep|
  opening-cut` (galaxy-projector-handoff.md "GX4").
- **Built 2026-11-18 (lane GXR); in the game: ME2's system and galaxy views (a planet and the relay picked, the Normandy flown
  there on the map's stick, selected, A; a cluster picked in the galaxy view, the map's cursor put on it, the relay jump) and
  ME3's system and cluster views (a station picked into its orbit view; a system flown into from the cluster
  view; ME3's A is the map's own `SelectGalaxyItem`, not a GUI event):** the right controller's ray picks on both sequels' maps (ME1's
  way), the stick stays the game's: `core/vr/GalaxyRay` (unit-tested) and `game/GalaxyRay` (one module for ME2 and ME3, called by
  the flow): the map's selectable objects projected through the map camera, the nearest to the ray's point on the map's panel
  hovered, the trigger picks it: the galaxy view's cursor put on it and the map's A (its GUI event), or, where the map's cursor
  is the Normandy (ME2's cluster and system views), the ship flown there on the map's own stick (never moved by us: the flight
  and its fuel stay the game's) and A on arrival; in ME2's orbit the ray aims the scanner's reticle where it meets the planet
  (`SFXGameModeOrbital.ReticleRot`), the game's LT and RT scan and probe there. `[Galaxy] rayPick`, `rayScan`; `mevr galaxy ray
  ...` (galaxy-projector-handoff.md "2026-11-18"). The PC map's own mouse mode was read offline: it ignores the mouse in the pad
  mode, which is why the earlier pointer clicks did nothing. Left: ME2's orbit scanner by ray (the planet view's "Start Scanning"
  wasn't reached by script: GUI A and `HandleSelectPlanet` didn't start it), ME3's galaxy view (galaxy-projector-handoff.md
  "2026-11-18").
- **Left:** ME2's travel and arrival through the flow (a relay jump: `tab-right`, then `mevr guikey 12`), ME2's console that
  stopped opening the map in a relaunch (open, not the flow), the opening cue seen on both; ME3's system scan (a replayed LT
  started none), orbit (mode 12) and the probe (no scannable planet in the fixture's reach), the captures' post-process chain,
  the headset; on ME2 orbit and the scanner in the window (its probes and mining: one launch per press);
  `vr::galaxy_map::ReadTableSettings` and one input lease for ME3; ray picking and ME2's scanner by ray in the game (GXR's
  code, above: the flight on the written stick, the scanner's frame, ME3's A as a GUI event are the open questions).
- **The owner, 2026-11-17 (night)** ("whichever gives us the great approximate experience to what we have on me1"): ME3's
  map over the projector **stays on by default**; the **depth of field off near the projector is accepted** (ME2's, forced by
  its render fault). Ray picking on both maps and ray aiming of ME2's scanner come next, from a lane after GX4 (the flow's
  `flow::Adapter::pointAt` is the hook for it: a hit on the window as a map position plus a select; not built).
- **Closes when:** the native map shows over the physical projector with the CIC in stereo around it, on each sequel;
  one probe becomes zero after exactly one launch on ME2.
- **Waits for:** T16. **Who:** GX (ME3), GX3 (ME3's remaining steps), GX2 (ME2), GX4 (one flow), 2026-11-17.

#### T43 Controller input [G49]
- **State:** LE1 done · LE2 headset · LE3 headset
- **Lane BETA3 (2026-11-27):** ME2's right stick double-click seen recentering on the fake headset (`halcyon le2 bridge: the right stick double-clicked: recenter`); a single click and a 0.6 s hold did not.
- **Lives in:** `plugin/PadMerge`, `game/GamepadMapping`, `plugin/XrHost`, `core/xr/Input`.
- **Left:** the both-sticks hold and the right stick's double-click in a headset on each sequel (rule 16).
- **Done (lane M2W, 2026-11-18):** the sequels keep the left stick click from the game while it is the mod's crouch toggle
  (`Options::modCrouchClick` across, `keepCrouchClick` host-only, as the right click's `keepPowerClick`); LE1 unchanged.
- **Done (lane BETA2, 2026-11-27; the audit's gap):** the sequels' controller recenter was their renderers' double Back (the
  left grip with the menu button, `GamepadMapping.cpp`, le2/le3 `me2_menu.cpp`), which needs the menu button (rule 16), while
  the controller guide (`core/vr/MenuSettings.cpp`) said "double-click the right stick" on every game. Now ME1's gesture on the
  sequels too: `gamepad::RecenterFromStickClick` (Halcyon LE1's counting: two presses within `kRbDoubleClickMs`, press to
  press, never in the both-sticks chord; unit-tested) on the published controllers in `HalcyonSequelBridge`'s
  `OnFrameBegun`, asking `renderer::RequestRecenter` (the renderers' player-asked recenter, tilt correction included); not
  while Halcyon's own menu is open; nothing while our menu or the calibration has the controllers. The second press is
  ignored by the power wheel's hold as on ME1, and on foot R3 never reaches the game (`keepPowerClick`); outside the modes
  where the mod owns the click the game gets both presses too, as ME1's R3 does. The guide is now true on all three games; the
  double Back stays for a real pad. Built and unit-tested, not run.

### Powers, the squad, voice, conversations

#### T44 Powers at the left hand [G29; Forks 6]
- **State:** LE1 done · LE2 headset · LE3 verify
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME2 seen: the whole wheel,
  biotics 10 of 10, the bolt, the arc. ME3 seen: the lock, the push and the arc at troopers, the bolt, the QA Vanguard; its
  gestures recognised but not cast at a hostile (research/86 section 10, research/88 section 11). The cast animation plays in
  front of the eyes on both (B5, T55): composed off the drawn body since lane BETA10 (2026-11-28, research/76 section 14).
- **Lives in:** `game/PowerWheel`, `core/vr/PowerWheel`, `plugin/PowerWheel`; ME3's facts in `game/Le3Powers.hpp`.
- **Left:** one sequel power reader (ME2's roster is read twice: `le2_squad::Powers` and `PowerWheel`'s own).
  **ME2:** seen by script on Save 4, 2026-11-17 (lane SQ, `tools/le2-halcyon-run/powers.ps1 -Drone`: every tile by the
  hand and the stick, the tap, the coach, chest and gun self-casts, the lock and the push at a drone; research/55 "The
  whole wheel on Save 4"); left: Slam's effect on its target, evolved powers, other weapons, the headset. **ME3:** the
  roster read on Save 31; everything past it waits for the combat save (`powers.ps1 -Game LE3`,
  research/le3-combat-fixtures.md).
- **Biotics by gesture** (the owner, 2026-11-23; research/88): one Biotics tile; with the left trigger held and the hand
  off the gun the lift, push, pull and slam (open hand, and the same with a fist: the fist layer), the hand on the chest
  with the grip the shield; each gesture's power per game
  and assignable (`core/vr/BioticGestures`, unit-tested; `TickBiotics` in `game/PowerWheel`; the how-to card
  `Coach::Biotics`). Built for all three games, on by default, not run in a game. Open: the fist layer's defaults,
  Singularity on the sequels' lift, and a better design for the squad's weapon changes and power use (research/88 section 7).
  **The hand glows with the focus, the wrist's ring is the timer** (the owner's choices of 2026-11-23, research/88 section 8:
  our glow on the hand, the glow plus a ring): `biotics::StepLook`, `vfx::EvaluateHand`, HostServices v46. Seen on ME2 (an Adept
  from the QA tool's `le2-adept-biotics` spec: a focused push cast Throw at the level's drone, the ring refilled, the tick
  came); ME1 and ME3 draw it once their renderers call `MevrSeams::EyeEffects` (research/86 9.12); the headset not yet.
  **Tech by gesture** (the owner, 2026-12-01; research/88 section 15): a Tech tile, the same motions, the tech powers by what
  the hand does (`Kind::Tech`, `[PowerWheel] tech`, `techLift` ...), the card TECH, the hand orange. Built for all three games,
  unit-tested, its labels checked against the game files' power census (which also fixed ME2's Cryo Blast, Energy Drain, Tech Armor and Tactical Cloak on the wheel); not run in a game.
  **Individual cooldowns** (the owner, 2026-12-02: "fully adopt the idea of individual cooldowns like Mass Effect 1 has",
  Shepard only; [research/107](../research/107-individual-power-cooldowns.md)): each of the player's powers recharges on its own
  on ME2 and ME3, its own length as the game computes it; the squad keeps the game's shared cooldown. One module,
  `game/SequelCooldowns` (rules `core/vr/CooldownSharing`, unit-tested), two adapters: ME2 clears `SFXPower.UsesSharedCooldown`
  on the player's power instances (the game's own per-power path), ME3 narrows `SFXPowerManager.SetSharedCooldown` to the
  calling power for each call (a CallFunction bracket). `[PowerWheel] individualCooldowns = 1`, `mevr cooldowns
  [status|on|off|auto]`; the wrist's ring and "ready again" per gesture. Fake-headset results: research/107 section 7.
- **Waits for:** T05's fixtures (ME3). **Who:** GF (the reader); the checks: SQ.

#### T45 The squad's weapons wheel [G30, G57; Forks 5]
- **State:** LE1 build · LE2 build · LE3 build
- **Lives in:** `game/SquadWeapons`, `core/vr/SquadMenu` (`RouteTrigger`), `plugin/WheelPanel`, `core/vr/WheelCrop`.
- **Done 2026-11-16:** one tick for all three games (GF, Forks 5); ME2's names from `SFXPawn.GetPrettyName` and an
  equip seen on ME2 (GF2: Miranda's pistol, 6 of 6 pulls; ledger G30).
- **Done 2026-11-18 (the owner, in the headset on ME2: "just remove the custom menu and just always default to the classic
  menu"; question 9):** our drawn menu is gone on every game (`TickCustom`, the paged inventory, `plugin/SquadPanel`,
  `[Squad] style = custom`, which an old file moves to native once, `gamepad::kFlagSquadMenu`, HostServices v11's
  `setSquadMenu`, retired). One rule says who a pull is (`squad_menu::RouteTrigger`, `TestTriggerRoute`): ME1 on foot with the
  left hand off the gun opens the game's wheel itself (unchanged); everywhere else, the sequels always, the pull is the game's
  own LB, whose hold opens the same wheel. The sequels keep the roster and `GiveWeapon` (`game/Le2SquadWeapons.inc`) for T46.
- **Left:** the owner's check on ME2 and ME3 with the left hand open (notes/headset-checklist.md); whether ME1 with both
  hands on the gun should also open the wheel itself (no 0.3 s hold, no tap that swaps Shepard's weapon) rather than through
  the game's LB is not asked yet.
- **Built 2026-11-18 (lane AU1):** the game's weapon and power wheels on their own quad at the hand on every game: LE1's code
  moved unchanged out of `HalcyonOverlays.cpp` into `plugin/WheelPanel` (the crop's measurement, the mod's `setWheelPanel`
  settings, the placement, the quad, its log lines), composed by LE1's overlays and by `SequelOverlays.cpp` (before the HUD
  panel is cleared, as the HUD pieces); the wheel's mode through `engine/GameAdapter.hpp` (ME2's 1 and 2, ME3's 3 and 4).
  Not seen in a sequel yet: `[MEVR-WHEEL]` lines and a `wheel` layer in a snapshot with a wheel up.
- **Closes when:** with two squadmates, the left trigger opens only the game's weapon wheel at the hand (the left hand open
  and on the gun), every carried weapon can be given from it and the recipient's equipped weapon is seen to change; LE1's
  same-pose check passes. Detail for ME2: [M6 guide](le2-m6-implementation-guide.md) package B.
- **Who:** GF.

#### T46 Squad orders, placement by an arc, the squad's answer [G31, G32, G34]
- **State:** LE1 done · LE2 verify · LE3 build
- **Lives in:** `game/SquadContext`, `game/SquadOrders`, `game/SquadPlace`, `game/SquadAck`, `core/vr/Squad*`; ME2's
  facts in `game/Le2Squad.hpp`.
- **Done 2026-11-17 (lane SQ):** ME2's placement seen on Save 4 (`tools/le2-halcyon-run/place.ps1`): the squad wheel,
  the arc, both squadmates holding 0.27-0.38 m from the ring, one alone, the double B back; the hold order needed the
  squadmate's move marker placed first (`BioPlayerController.UpdateMoveToIndicator`, `le2_squad::PlaceMoveIndicator`,
  ME3's too). Placement is on by default on ME2 as on ME1 (rule 19: ME1's value). research/54 "ME2 placement and orders
  on Save 4".
- **Done 2026-11-27 (lane BETA6, research/le2-tutorial-gates.md "Lane BETA6"):** ME2's power order casts. The shared
  dispatcher's ME2 route is the game's own henchman power order, `BioPlayerController.HenchmanOrderUsePower` then the
  henchman's `BioPawn.OnPowerOrdered` (what the game's own power wheel calls on a squadmate's power, traced), not
  `SquadOrderUsePower` + `ApplyTacticalOrders` (the native queued nothing on the henchman's AI; the other is the player's own
  order). Seen at Lazarus: Jacob's Pull at a mech of `BioSquadCombat_4` (`InstantUsePower`, `OnCastAt`, the LS65 tutorial's
  gate), Wilson's Overload ordered (LS87's `SFXSeqEvt_OrderedPower`, the mechs and crates went). A VR player orders a power
  by voice ("Jacob, pull") or on the game's power wheel (the right stick click held, the left stick toward the squadmate's
  power, A: Jacob's at 270 degrees), neither needs a menu button. **Since 2026-12-01 the click opens the squad's own power
  wheel instead** (below).
- **Built 2026-12-01, every game (G64; the owner: "emulate how we do our own power selection wheel and then map that to the
  right analog stick"):** the squad's power wheel at the right hand replaces the game's on the right stick click: the first
  squadmate's powers down its left side, the second's down its right, the game paused as under the game's wheel; the hand (or
  the right stick) lights one, Shepard's targeting is lent to it (its marker), A orders it through the shared dispatcher
  (`squad_orders::GivePower`: each game's power order above) and closes it; one order per opening (the owner's choice).
  `core/vr/SquadPowerWheel` (unit-tested), `game/SquadPowerWheel`, HostServices v51; docs/systems/powers.md. Seen on ME2's
  Save 4 on the fake headset (Jacob's Pull cast at a drone the lent lock marked); ME1's save had no trained squad power (an ME1
  order, `AddUsePower` with a target, is [verify]); ME3 not run; the closing check below covers them ("cast the power given").
- **Left, ME2 and ME3:** attack orders in combat; ME3's everything (the combat save: `place.ps1 -Game LE3`).
  **ME3 adds** healing and revive.
- **Done (lane AU4, 2026-11-18):** the acknowledgement (G34): `game/SquadAck` hears the AI's own `TriggerVocalizationEvent` on
  both sequels (ME2's Save 4: moves 7, follows 8, 4 of 4 in a 3 s window); a standing order's "calm" reads the game's own
  combat flag on both (ME3's was "a gun is held"); research/54 "The squad's answer and calm on the sequels". Not seen: ME3's
  answer (no squad in its fixtures), the combat flag true in a real fight.
- **Closes when:** each living squadmate is seen to attack the target given, cast the power given, walk to the ring and
  hold, and come back on a double tap. Detail for ME2: [M6 guide](le2-m6-implementation-guide.md) package C and
  [le2-m6-squad-implementation.md](le2-m6-squad-implementation.md); for ME3: research/le3-squad.md.
- **Waits for:** T05's fixtures (ME2: Miranda and Jacob on Freedom's Progress). **Who:** nobody yet.

#### T47 Voice orders [G33]
- **State:** LE1 done · LE2 verify · LE3 verify
- **Lives in:** `src/voice`, `plugin/Voice`, `plugin/VoiceModel`, `game/Voice`, `core/vr/SquadParser`.
- **Left:** a microphone run, or `voice.request wav`, per game (ME2's protected voice run timed out before launch).
  **ME3:** its model tier compiles in only when LE2 is built too (the llama block in `CMakeLists.txt` tests
  `TARGET halcyon-le2`). Detail for ME2: [M6 guide](le2-m6-implementation-guide.md) package D.
- **Waits for:** T46. **Who:** nobody yet.

#### T48 Thespian mode [G35]
- **State:** LE1 done · LE2 build · LE3 verify
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** ME2's srText fix
  (a8099b26) unverified (`mevr thespian cards` at a wheel); no mute or `SkipNode` on either sequel, so Shepard's line plays
  after the player reads it; ME3's reader seen, the spoken selection unseen.
- **Lives in:** `game/Thespian`, `plugin/Thespian`, `core/voice/ScriptMatch`, `core/vr/Thespian`.
- **Left, ME2:** replies are taken by native slot, with no mute and no `SkipNode`, so Shepard's recording plays after the
  player has read the line; normal and Investigate replies and both interrupts unproven. **ME3:** the reader works on
  three native wheels; spoken selection is unproven and Shepard's playback stays until a mute path is verified. See
  [question 8](#open-owner-questions). Detail for ME2: [M6 guide](le2-m6-implementation-guide.md) package E.
- **The skip on the sequels (lane BETA13, 2026-11-28, [research/95](../research/95-action-cameras-focus-thespian.md) section 3):**
  the player's own skip of a line is `SkipNode` on both sequels too (ME2 `BioConversation.SkipNode` from the wheel handler's skip
  command, ME3 `BioConversationController.SkipNode`), so ME1's pending commit skips a spoken reply's own line there as well
  (`kSkipSpokenReply` on every game; behind `[Thespian] on`, off by default). No mute before the skip: ME1's ISACT voice place
  isn't the sequels' Wwise. **ME2 checked by script** (Samara's conversation on the VR career's Save 36, four wheels): each
  spoken reply's line skipped 31-32 ms after the commit, the next line 125-141 ms after it; the spoken run and the stick run
  from the same save leave the same plot (`tools/le2-save.py diff`: only the play time differs; both set the same plot
  booleans 3268, 3281, 4937 and integers 257, 275); ME2's srText cards seen ("a wheel to speak"). Not run: an Investigate
  reply, an interrupt, a WAV through the recognizer. ME3's spoken selection still can't be run on the fake headset (the host's
  input lease needs a focused XR session, research/le3-dialogue-cinema.md; refused at the docking officer's wheel): the
  headset's.
- **Closes when:** a spoken reply and the same reply taken by the stick leave the same plot state (saves compared), for
  an ordinary reply and an Investigate reply, on each sequel.
- **Who:** BETA13 (2026-11-28).

#### T49 First-person conversations in the world [G36]
- **State:** LE1 done · LE2 in progress · LE3 in progress (release scope since 2026-11-19, rule 9)
- **Confidence plan** (2026-11-28): [docs/scene-confidence-plan.md](scene-confidence-plan.md): the gaps, the steps (any
  scene on demand, rules and canaries, repeated sampled runs, a headset pass, ME1's batch, cost and soak) and a proposed pass target.
  Step 2 done on the sequels (lane RULES1, 2026-11-29, research/98 section 10): the walk's own audit (`game/SequelWalk.inc`,
  `player.walk.audit`) and the rules `walk-through-wall`, `walk-off-ledge`, `walk-across-trigger`; a canary per rule and game
  (`tools/scene-audit-canaries.json`, `tools/scene-audit-canaries.ps1 -Game LE1|LE2|LE3`, ctest `mevr-scene-canaries`): every
  canary fired on the fake headset (ME2 11 rules, ME3 4; ME1's 6 by its earlier runs), the rest named with why; found
  `person-not-drawn` blind on ME3 to a hidden stunt actor. ME1: its batch (step 5).
  Step 3 on ME2 (lane RUNS1, 2026-11-29, research/98 section 11): 39 plays of 11 scenes (the set 3 passes, 8 scenes by
  scene-reach 3 runs each): framed 75% and stage 38% of plays with a finding no baseline excuses, mostly repeatable per start
  (face-off-you in 4 scenes every play); the predictor recalibrated (in-a-line hit 1 of 3, nothing trusted beyond the places);
  ME3 not played: its eyes-off-body canary stays quiet (the body now goes down off Avina's platform with the player).
  Lane RUNS2 (2026-11-29, research/98 section 12, partial: stopped for the owner's beta test): the test tools fixed (ME3's canaries
  with the test switches `mevr convo walkpin` and `bodyaway`, 3 of 3; a baseline key per set entry; the final mode after the begin
  line, research/99's counts corrected; canary plays out of the ledger); ME3 19 plays of 6 scenes, 53% with a finding no baseline
  excuses (Oraka's too-close and speaker-behind, the wounded batarian's in-a-line and face-off-you, Aria's seat in-a-line: every
  play); ME2's set rerun with the per-entry keys not yet played.
  Step 3's top six ME2 faults to their causes (lane FIX2, 2026-11-29, research/96 section 7): fixed on by default an authored
  formation kept moving nobody (`worldAuthoredHold`, the sequels had formed the circle on the next tick: Tali's reintroduction),
  the absent rule's sight range (`worldAbsentSightM` 40: the Illusive Man's call 284 m away to the 3D screen) and the audit's
  not-drawn at a cut's record; an option off (`worldSquadFallback`: a squadmate whose ring walk the AI refuses walks beside the
  player); the rest the runner's pushes and starts or the scene's own poses (owner options in research/96 7.4). Unit-tested and
  the audit re-judged on RUNS1's records; the game plays are owed (research/96 7.3).
  Continuity on the sequels (lane POSE1, 2026-11-29, research/le2-conversations-in-world.md section 21; the owner: Jacob's "discrete
  animation frames"): measured first (the live audit's `pose-jump`; Miranda's first meeting 21 jumps, 16 of them line starts that put
  a body up to 2.41 m off its pawn), then a continuity layer on the shared core (`core/ik/Inertial`: inertialization or dead
  blending with a glide limit and a root lock; `core/vr/SceneContinuity`: the property, ME1's re-face as the facing's rule with the
  camera's cheats dropped and real re-stages carried out out of the player's sight) and the sequels' adapter
  (`game/SequelContinuity.inc`, `engine/ScenePose`); the menu's bug report carries the scene's trail (`scene/scene-trail.json`). On
  the fake headset the jumps in the player's sight went 3 to 0 (Jacob's catwalk talk) and 1 to 0 (Miranda's), the pose jumps 7 and
  16 to 0; the tech-powers lesson was not reached by script. ME1 unchanged (its compiled objects compared); ME3 built and
  unit-tested, not run; the headset check owed. Its keys are on by default in the world mode and wait for the owner's yes
  (docs/systems/conversations-world.md "Continuity").
  The continuity census (lane CENSUS1, 2026-11-29, research/103): every line's pops of every ME2, ME3 and ME1 conversation predicted
  from the game files (`conversation-scan --pose-census`, `tools/pose-census.py`: each line's start pop, the jumps inside it, the
  facings set at once and the re-stages, sorted by what the layer does), calibrated on POSE1's sessions (start pops within 1.2 cm on
  11 of 14 measured jumps, every one of 30 cm or more; facings exact on 10 of 11; the misses a mech playing a human set and our
  squad's own turn); the distribution (ME2: 2,778 root locks in 1,808 lines of 294 scenes, 196 pops over 3 m drawn as is in 73
  scenes; ME3: 3,284 and 351 in 105 scenes) and a play-next list per game; the ledger's rule `pose-jump`; the trail's absorbed events
  and, on a development machine, the ring of the last 50 scene trails (`%LOCALAPPDATA%\MEVR\scene-trails`) for calibration from the
  owner's own play. Offline only; the ring not yet seen filled in the game.
  Stage once (lane STAGE1, 2026-11-30, research/le2-conversations-in-world.md section 22): one place per person for the whole
  conversation on both sequels. Each re-stage the stage asks for is judged where the person stands (the core's `cw::JudgeRestage`,
  `core/vr/StageOnce`, unit-tested; the adapter `game/SequelContinuity.inc`): to a similar location (within `worldStageOnceSimilarM`
  2 m of its home) with no wall between it is dropped, the person keeping its place, and the stage's later facings for that other
  place are faced from where it stands at whom they point (`cw::PointedAt`), else dropped; farther (out of the conversation's space,
  or anywhere for all but the squad) or past a wall it is a real move, walked with the game's AI or carried out of the player's sight,
  never on a way past the player (`cw::WalkPassesPlayer`); ME1's re-face for the player runs wherever he stands. Offline over the census
  (`tools/stage-once-plan.py`): of ME2's 1,040 re-stages 545 dropped (3 of them the camera's cheats), 359 real moves, 136 in scenes the
  scans have no stage for; ME3's 544 judged only by the walk-in that comes with them (no stage nodes in its scans). A line's walk-in
  is walked for real, never on the spot (2026-12-03, the owner's report, research/110; `worldPoseWalkIn = walk`, core
  `cw::JudgeLineWalkIn` in `core/vr/WalkIn`, all three games): carried to the scene's mark in step with the walk when the way
  matches it (0.6 to 1.6 times), as made out of sight, else stood still until it arrives; ME1 stands (no carry), and a mark its
  AI and the engine's walking can't reach (a box the person's width) is taken once out of the player's sight (Ashley's culmination,
  verified on the fake headset); offline on ME2 the legs on the spot 2,157 s to 0, 81 walk-ins carried; on Lazarus 3.85 s on
  the spot (the feet 8 m) under `lock` to 0 under `walk`, the carry not yet seen in a run; `lock` and `hold` stay as A/Bs. Keys
  on in the world mode, for the owner's yes (docs/systems/conversations-world.md "Stage once").
  The seat is the scene's (2026-12-01, the owner's ask of Jacob's meeting on Lazarus, research/le2-conversations-in-world.md
  section 24): a seat or crouch whose scene place for Shepard is past "where he stands" takes the player there under the seat's
  own dip (core `cw::SeatAtScenePlace`, the sequels' `SeatToScenePlace`; `[Cinematics] worldSeatAtMark` 1, `mevr convo seatmark`);
  within 1.5 m he sits where he stands. ME2 on the fake headset; ME3 built, not run; ME1 not ported (its game seats set the eye
  through `StepSeat`; whether an ME1 scene seats Shepard away from a walk-in is not checked).
- **Lives in:** ME1 `game/ConversationWorld`, `ConversationFlow`, `AuthoredMoment`, `engine/ConversationHooks`; the sequels
  `game/SequelConversationWorld` (one module, a per-game reader of the live conversation) on ME1's shared rules in
  `core/vr/ConversationWorld`; the host's v33 `setConversationWorld`, `plugin/WorldUi`'s conversation hold
  (`MevrSeams::WorldViewHoldBegin`), `MevrSeams::ConversationInWorld` in each sequel renderer's cinematic decision.
- **Why now:** the owner changed priorities on 2026-11-19 and made it part of the release on both sequels. The default stays
  ME1's: the 3D cinema screen; first person experimental, off unless chosen (Comfort > Conversations > First person).
- **The romance ride** (the owner, 2026-12-02, a special exception for the romance scenes only; docs/systems/conversations-world.md
  "The romance ride"): ME1 built (`[Cinematics] romanceRide`, off by default; not checked in the game). Left: ME2 and ME3's
  romance conversations, love-scene cutscenes and stand-ins from the census into `cw::IsRomanceConversation`,
  `IsRomanceMatinee`, `IsRideStandIn`, and the sequels' module calling the ride at its acted-on switch.
- **Done since (lane FPC2, 2026-11-20, research/le2-conversations-in-world.md section 6):** the placements and Shepard's track
  moves withheld at the source on both sequels (ME2's `SetPositionRotator` 0xA2D180 and `InterruptConversation` 0xB06390 found
  through the live vtables; ME3's 0xA29DF0 and 0x6BAFF0); moments (ME1's `worldMoments = view`) for the level cutscenes that walk
  Shepard, Tali's re-intro held in first person on ME2 with a dip at the join; the generated presence table (ME2 109, ME3 156
  conversations to the 3D screen, `cw::NoPlaceForPlayer`); the floor marker's rule and drawing (all three games; the walk's end
  in moments as its first source).
- **Done since (lane FPC3, 2026-11-20, section 7 there):** the eyes (ME1's opening keeps the view on foot; at his mark the
  first-person eyes from his head bone, learned on foot, `cw::NoteEyeFromHead`; their height the player's over his floor,
  `cw::EyeHeightStep`, ME1's `StepEyeHeight`); a Cut faces the conversation's owner; rides (ME1's `RideBase`: what Shepard
  stands on moves the pin); the camera's fade to black moves the player with Shepard (`worldBlackMoves`); ME1's handover into a
  GUI screen (`MevrSeams::ConversationHandover` in `WorldUiOwnsGui`); ME3's console fixtures (`mevr instances`, `activate`,
  `setloc`). Seen on ME2 (Tali's, Samara's) and ME3 (the docking officer): the eyes and their height; the presence table misses
  ME3's comm calls whose player VO track names `Player` (the docking officer stayed on the screen by the load rule).
- **Done since (lane HEIGHT1, 2026-11-30, research/69 item 50):** the eyes' height in every held view (conversations after the
  opening's first half second, and moments) is the floor lock's on foot every frame, on the three games through one shared rule
  (core `vr::floor_lock::StandFor`, `HeldBaseZ`, the host's `HeldApplies`; the adapters `StepHeldHeight` in ME1's and the
  sequels' modules); the easing (`cw::EyeHeightStep`) is the broken run `mevr convo eyeheight old`. Measured on ME1's fake
  headset at two heights; ME2 once at the null driver's height (Miranda's first meeting, every frame locked); ME3 not run.
  **Lane HEIGHT2 (2026-11-30):** ME2 (five held stretches: Miranda, Samara's Cut, Tali's moment apart and both her conversations)
  and ME3 (Aria, Avina, the refugee leader) played at 1.869 and 2.05 m with the old rule and the rule: every frame locked under
  the rule, the old one's errors up to -0.54 m on ME3 (the walk lifting Shepard's floor) and 3-5 cm at ME2's Cut opening; the
  sequels' runner replays version 2 recordings (`-StandEye`); the audit's eye-height rule is shared and on the sequels (it caught
  the Avina route's place 0.95 m over the floor). Left: a seated held view and ME3's moments; the walk that lifts a pinned
  Shepard onto furniture (research/69 item 50 section 4).
- **Done since (lane FPC4, 2026-11-20, section 9 there):** ME1's records from above on both sequels (`mevr convo stance[s]`,
  judged by `tools/scene_audit.py` unchanged: person-not-drawn, body-not-drawn and the rest; the canary `mevr convo hide
  body|person`); ME1's eyes stand-in (`worldLookEyes`: ME2 `BioPawn.SetLookAtTarget`, ME3 `SFXModule_LookAt.ChangeTarget`; seen
  on ME3); ME1's `StepSeat` (core `cw::StepSeat`) and walk-along (`worldWalkAlong`) in the sequels' conversations and moments; the view goes with Shepard where the player can't walk
  to him (`worldReachJoins`, 2026-12-24: Earth's slide on ME3, played on the fake headset; sequels only);
  the floor marker's black-move source; ME3 in the game (the embassies): its hub characters are SFXStuntActors, now the scene's
  people; the eyes on foot taken where the renderer draws them (ME3's 32 units above the game's camera), ME3's eye offset
  learned 31-33 forward, 10 up; why `mevr thespian pick` was refused (no input focus on the fake headset) and `mevr convo pick`;
  ME2: Samara "not drawn" was below ME2's 16:9 picture (kneeling, 29 degrees under a level gaze; the records' in-sight cone now
  follows each sequel's eye image, and the person-not-drawn canary is caught), Tali's reintroduction clean in first person, the
  view goes on from the held facing at a conversation's end (lane EXIT3's finding; not rechecked on ME3).
- **Done since (lane FPC5, 2026-11-20, section 10 there):** ME1's conversational circle and the squad's formation on both sequels
  (`game/SequelCircle.inc` on the core's rules, walked with `game/AiWalk`; ME2 walks to an exact goal actor, `StartToGoal`; ME3's
  hub stunt actors never walk), the subtitle under the speaker and the wheel in front (`game/SequelConversationUi.inc`, the host's
  `plugin/ConversationUi`, ME1's bands), the floor marker's waits source on all three games (`cw::WaitingTrigger`,
  `game/SceneWaits`) and ME1's black-move source in a curated walk, ME1's end facing (`cw::FacingOnFoot`, an ME1 bug);
  `tools/scene_audit.py`'s owner-walked and its broken run. Seen on ME2 (Tali's reintroduction, Samara's starter): the squad at
  its places 0.30 m off, the circle formed, the wheel and the subtitle in snapshots, both broken runs caught.
- **Done since (lane FPC-ME3, 2026-11-20, section 11 there):** the presence rules at the opening on both sequels
  (`cw::PresenceAtOpening`: ME1's two run-time rules and the owner's rule (a), everyone but Shepard hidden; Khalisah's interview
  seen going to the 3D screen); no `scale set` on the sequels while the world isn't drawn (`game/WorldDrawn`, the one gate for
  `game/SystemSettings` and `game/DepthOfFieldHold`; ME3's cab-ride hang); holding a conversation the game opened around a load
  stops the load after it (mechanism [verify]): the by-hand hold refuses it unless `force`; ME1's black move and the seat in the
  sequels' moments; the face axis +X on ME2 and ME3; a conversation whose lines walk Shepard on ME3 (the Prothean's moment:
  his track moves withheld, 0 findings).
- **Done since (lane FPC9, 2026-11-22, research/69 item 46):** the owner's ME1 reports: a cutscene that parks Shepard at the
  level's origin while filming elsewhere (the comm room's transmission, Ashley's introduction) is never followed into the sky;
  remote shots to the 3D screen by the camera's distance on all three games (`[Cinematics] worldRemoteShots = screen`, the default
  since the owner's yes 2026-11-22); the circle became ME1's formation on all three games (`cw::MakeFormation`, `cw::SeeEachOther`: the
  ring through the player and the owner, the squad on it by the least walking in all; nobody in a line), `scene_audit`'s
  `in-a-line`. The drop's "loading deck" is an owner question.
- **Done since (lane FPC10, 2026-11-22, research/69 item 48; research/le2-conversations-in-world.md section 18):** clusters round the
  speakers on all three games (`cw::PlanFormation`: Kendon's F-formation, the shape by the count, the 3 x 2 for six, the primaries
  across from the player, the silent in a second ring, `cw::FormationScore`; `worldCircleClusters`); authored formations kept by
  rule (`cw::AuthoredFormation`: an audience, a rank with a speaker among or before it, a group facing you keeps its people;
  `worldAuthored = keep` by default after the owner's answers); `scene_audit`'s `speaker-hidden`. The drop: the group stays by
  the Mako as the game stages it (the owner's answer, 2026-11-22).
- **Done since (lane FPC6, 2026-11-20, section 12 there):** ME3's "missing subtitle" was the career's subtitle option (off); with it
  on every line reaches the quad under the speaker (seen), the band now the frame's width (ME3's long lines spilled onto the panel);
  `mevr convo subtitles [on|off]`; a Cut opening waits for his mesh to follow the stage's teleport before taking the eyes from his
  head (ME3's refugee leader: the body 4 m off the eyes); the records list people only; ME3 fixtures by ride from Save_0090 (the
  wheel's positions, starts take input 0; Avina, the refugee leader, Oraka, Sommers held; Purgatory's drinks held as moments; the
  end facing seen on ME3); the first circle walk-up seen (ME2: Prazza walks 4 m into the circle), a walk the AI ends near its place
  now turns to the circle.
- **Done since (lane FPC7, 2026-11-20, section 13 there; research/69 item 45):** the owner's "Your head drives him" on all three
  games: in a held moment or conversation with the view with him, not seated and not under a dip, the player's head drives
  Shepard's body as on foot (core `cw::StepHeadDrive`, the torso's bend 80 and tilt 30 degrees; arm IK in the sequels' moments,
  first person whatever his animated head does), his body hidden where it can't reach (his drawn head over 0.6 m from the eyes
  for 0.25 s). ME3's Purgatory drink: his drawn head 0.10-0.18 m from the eyes instead of 1.05 m, the glass in his hand at the
  bar, 0 findings; the broken run (`mevr convo headdrive off`) caught by `eyes-off-body`. The arms: the sequels' moments keep the
  animation's hands, ME1 and every conversation the controllers.
- **Done since (lane FPC8, 2026-11-20, section 14 there):** the owner's "pick up the drink, and bring it up to his face": in the
  sequels' head-driven moments each scene hand is retargeted by what it's near (core `ik::scene_hands`, in `engine/BonePose`'s write):
  near the animated mouth onto the driven head (the glass at the player's mouth, tilted as authored), away from it at the animation's
  place within the arm's reach, a half-second swing between. ME3's Purgatory drink: the glass 0.03-0.22 m from the drawn mouth at the
  sip (0.51 m before); ME2's Kasumi bar (the first ME2 moment that owns the arms): 0.12-0.22 m (0.70-0.97 before); the props ride the
  hand bone in the same frame; `prop-off-mouth` catches the broken run on both. Open: the pick-up stops 0.8-0.9 m short of the bar's
  glass (the animation leans over the bar; owner question), ME2's drink leaves his head 0.45 m from the eyes.
- **Done since (lane AUD3, 2026-11-28, [research/97](../research/97-me3-first-person-audit.md)):** ME3's first-person audit and
  the owner's walking question. The census (`tools/sequel-scene-census.py --game LE3`: ME1's kinds and verdicts, the sequels'
  verdict, what holds the player still; 843 conversations played in the conversation mode, 535 held in the world, 308 to the 3D
  screen by the tables); ME1's walk guard on the sequels (`game/SequelWalk.inc`: the floor, walls, the edge of a trigger the level's
  script listens to, `worldMoveTriggers 2` the sequels' default, ME1's 1 stopping ME3's hub walks at streaming volumes; the squad and
  the owner kept clear of the drawn eyes, the seat in moments and while walking; ME1's walking keys read; `mevr convo walkguard`,
  `walktriggers`); when the stick walks is the core's
  `cw::DecideWalk` and the circle follows a walk-and-talk (`cw::FollowSceneWalk`); the walk measured per scene (`walk:` end lines,
  `player.walk`, `mevr convo walking`); ME3's regression set `tools/conversation-audit-set-le3.json` and its baseline. The options
  for the owner are research/97 section 5.
- **The owner's answers on walking, 2026-11-28** (research/97 section 5.6; the sequels only, ME1 keeps its rule until an ME1 batch
  with its regression set): "When wheel is up we'll maintain not being able to walk" (the wheel-up walk lane AUD3 built behind a
  switch is removed, not kept behind a setting), and "Yes" to the rest: with the wheel down the left stick walks at up to 1.4 m/s
  (`worldMoveSpeedMS`) inside 4 m (`worldMoveLeashM`); the circle follows a walk-and-talk (continuous moves only, a jump leaves it);
  no walk with the wheel up, after a pick until the stick is let go (and through a cut), seated, in the game's black screens and
  1.5 s after, on a moving lift or ride, or while a scene action has his hands; a step stops at walls (doors included), ledges,
  people and the triggers the level's script listens to (`worldMoveTriggers 2`, now the owner's choice). One rule, no switch
  (lane WALK1: `cw::DecideWalk(latch, facts)`, `tests/ConversationWorldTests.cpp` `TestSequelWalk`).
- **Done since (lane AUD2, 2026-11-28, [research/96](../research/96-me2-first-person-audit.md)):** ME1's audit done on ME2. The
  census (`tools/sequel-scene-census.py --game LE2 --doors`, its start-position flags folded in from this lane): ME2's 625
  conversations played in the conversation mode, 434 held in the world (ME1's verdict rule would send 280 to the screen: ME2's moving
  camera booms), 55 of them with the drawn scene out of reach from where the player engages (a door: the scene's own, one the player opens, a placed one;
  or beyond the 4 m boundary); ME2's walking gestures never moved Shepard's pawn (0 put-backs in every held ME2 conversation
  logged). The owner's Miranda scene is `procer_vixen_intro_d_dlg` (Lazarus's shuttle bay: A at the door-shaped
  `SFXPointOfInterest_3`, the line's matinee slides the scene's own door open, Miranda beyond it), reached by `lazarus-fixture.py
  --state 100`. One audit runner for both sequels (`tools/sequel-conversation-audit.ps1 -Game LE2|LE3`, ME2's set and baseline
  `tools/conversation-audit-set-le2.json`, ME3's AUD3's `-le3.json`). Fixed under ME1's rules: the walk guard's walls count a closed door
  (an actor; `mevr convo walkguard doors off` the world-only line). Built for the owner's answer: `[Cinematics]
  worldStartPlace = scene` (the walk-in's boundary and the floor marker at Shepard's mark; the stage's later places for him judged
  by ME1's opening rule); research/96 section 3.5 has the options.
- **The owner's answer on start positions, 2026-11-28** (research/96 section 3.5, option (b): "Let's use your recommendation."):
  `[Cinematics] worldStartPlace` defaults to `scene` on the sequels: ME1's walk-in, the walking area's centre and a pale ring on
  the floor at Shepard's mark, he walks in himself; the stage's later places for him judged by `cw::DecideOpening` (a walk-in
  within one space, a move under a dip into another). `player` stays the setting's other value, `mevr convo startplace` stays.
  ME1 keeps its own walk-in (no ring at a walk-in's mark there: an ME1 batch).
- **Done since (lane CIRC1, 2026-11-28, [research/96](../research/96-me2-first-person-audit.md) section 6; the owner's "Run the
  fix"):** the circle's walkers out of the way on both sequels. The cause of research/96's doorway finding: ME2's `MoveToGoal` ends
  a walk 0.8-1.1 m short when it bumps round Shepard's pawn, and `game/SequelCircle.inc` took that stop for an arrival wherever it
  was (Jacob 0.38 m from the eyes, Wilson on the line to Miranda). Now where each circle or squad walk ends is judged (core
  `cw::InTheWay`: in the player's face, or between his drawn eyes and a speaker) and a walker in the way walks on with the AI to its
  place, else to the nearest place out of the way (`cw::AsideCandidates`); `[Cinematics] worldCircleClear` (1), `mevr convo circle
  clear on|off|auto`, the broken run `mevr convo circle inway on` and ME2's canary `walker-in-the-way`. ME1 unchanged by its
  compiled code (the rule is shared; ME1's stalled walker is the same gap there, an ME1 batch). ME3's Avina set entry starts where
  its baseline's play did, place and facing (the ride had left the player 25 m off, a Cut), and its baseline was re-recorded from
  that route (played fresh, her first line comes before the wheel and the walk check's first push walks; research/97 section 9).
- **Done since (lane SCN1, 2026-11-28, [research/98](../research/98-scene-ledger.md)):** the scene ledger, all three games:
  `tools/scene-ledger.py run --game LE1|LE2|LE3` predicts every scene's audit findings offline by the core's own rules
  (`tools/scene-predict`, `mevr-scene-predict`; the scanner's `pawn` records and stage nodes), prints the predicted error rate per
  kind and rule (ME1 14%, ME2 15%, ME3 17% of the scenes shown in the world with a predicted finding), the calibration against
  every scene played (Shepard's mark exact on ME2 and ME3, the people 83-95% within 1.5 m; the composition rules not yet
  trustworthy: research/98 section 5) and a play-next list; `diff` before and after a change. The sequels' live audit in normal
  play (`AuditStep`, ME1's summary line; `tools/conversation-session.py --game LE2|LE3`), a log only.
- **Done since (lane REACH1, 2026-11-28, [research/99](../research/99-scene-reach.md)):** any scene on demand (the confidence
  plan's step 1): `tools/scene-reach.py routes --game LE2|LE3` gives every ledger row a route (the save, fixture, ride or the game's
  own `open` that brings its level; the nav graph's walk up from a door or from where the arrival left the player; A, the trigger,
  else the level's script from its event's first action), `tools/scene-reach.ps1 -Game LE2|LE3 -Scene <key>` drives it with the
  records from above. Sampled on the fake headset: ME2 7 of 18 scenes started, ME3 8 of 17 (all held in the world); a black screen
  and a seat held on both; no ride and no continuous walk-and-talk reachable from this machine's saves (ME3's Anderson scene streams
  only as the prologue is played).
- **Left:** the presence table seen on ME2 (no reachable fixture in the two saves), the script's GUI black screen,
  a scene that waits for the player (no fixture), seats and walk-along seen, Miranda's and Joker's ME3 scenes (not in Save_0090's
  plot), rides, the black move and the handover seen on ME3, a conversation begun on foot that ends into a cab ride. Each item on
  ME2 and ME3 alike.
- **Closes when:** an ordinary conversation, Tali's meeting and the Miranda scene play in first person on the fake headset
  with the body drawn, the eyes at the player's height and a clean return to gameplay, and the 3D screen unchanged with the
  option off (snapshots and stances under `%LOCALAPPDATA%\MEVR\sessions`); then the owner's headset pass.
- **The owner's answers, 2026-11-19** (research/le3-conversations-in-world.md section 9, all three (a), on all three games; the
  defaults of the first-person mode): (1) the sticks are ME1's: the left stick walks only while the wheel is down and steers it
  when it is up, the right stick turns (the slice's right-stick wheel goes); (2) Shepard walked by a line or a level matinee is
  ME1's moment rule with ME1's current defaults (`worldMoments = view`, walk-along, the game's black moving the player with
  curated walks excepted), Shepard's walk withheld at the source through each game's hooks instead of the slice's pin, never an
  automatic guided walk to a mark (`worldWalkInS = -1`); (3) scenes with no place for the player go to the 3D screen from a table
  generated from the scan (presence-based), never typed by hand.
- **The owner's answer, 2026-11-20 ("Yes, by rule (a)")**: a conversation where every speaker except Shepard is hidden at the
  opening (ME3's Khalisah interview `citprs_khalisah2_d_dlg`, the video calls) goes to the 3D screen at its start, by a run-time
  rule in the spirit of ME1's presence rules, not a list and not first person: `cw::PresenceAtOpening` (unit-tested, with ME1's
  two run-time rules) in `game/SequelConversationWorld` on ME2 and ME3 under ME1's `worldAutoScreen` (research/
  le2-conversations-in-world.md section 11.1). ME1's own presence rules don't cover that case (reported; ME1 unchanged). The
  docking officer's comm call is not caught by it (its officer is shown, in a void): it stays on the screen by the load rule.
- **Who:** lane FPC (ME2, then ME3 on the same module), after another session's ME3 core slice (bff358d3 and its follow-ups).
- **Rules that carry over** (the owner, 2026-11-16, "this will be a bigger deal in me2"; research/69 items 41 and 42): the
  game's fade to black always moves the player with Shepard (curated walks excepted); what Shepard stands on carries the
  player (lifts, trams, shuttles: `Engine.Actor.Base`); freedom of movement everywhere except seated scenes, and every
  sit-down supported in first person, the view sitting with Shepard's head (`StepSeat`, `cw::IsSeatedScene`; the owner: "any
  of the types of sit down based interactions that happen across all three games"; research/69 item 43). ME2's lifts,
  shuttle rides, cockpit chairs and bar and couch scenes make these the port's first checks; sits inside a matinee (no
  conversation) are not covered yet.
- **People leaving a scene walk away first** (the owner, 2026-11-19, of Udina vanishing after the council hearing; lane EXIT,
  research/conversation-exits.md): the shared rule `core/vr/ConversationExit` (unit-tested), ME1's adapter
  `game/ConversationExit` with `engine/ExitHooks` (the deactivation, BioActorBehavior.SetActive through ProcessEvent),
  `[Cinematics] worldExit = walk` by default with the first-person mode; on the fake headset Udina walks off with the game's AI
  and goes once out of sight, the audit set's `popped-out` canary is caught (2026-11-20). **ME2 and ME3 since lane EXIT2**
  (2026-11-20, section 9 there): the same module with a sequel adapter; ME2's `Active` row is `Engine.Actor.SetActive` through
  ProcessEvent (`AActor::execSetActive` `0x4BC510`, Ghidra), ME3's `BioSeqAct_SetActive` is script, so the hook (`0x4BFAF0`)
  steps over a withheld call on the script's own frame; the people from the sequels' module, its cut counter for the dip (and
  on foot through the armed word); on ME2's fake headset Tali and Prazza walk off after her reintroduction and go under the dip, the broken
  run is caught by `vanished-in-view`. **ME2's walk is the Kismet's own since lane EXIT3** (section 12 there): `SFXAI_Core.MoveToGoal`
  to a navigation point along the AI's path (the places include navigation points the eyes can't see with a path, asked with UE3's
  constraints), so Tali and Prazza walk out of sight in 2-3 s and go with no dip; ModifyPropertyPawn's Activated is `0xA7A010`.
  **ME3 in the game since lane EXIT3** (section 11 there): its hub people are stunt actors (held,
  never walked: no AI), read from the controller's owner, found actors and extras too; the hub's crew members (`hench_` tags) are
  squadmates (owner question 7); at the Prothean's moment the script path held three people in view, the op's loop and the level's
  script went on, the broken run is caught; ME3's walk (`MoveToSlot`) still unchecked (no pawn in a hub conversation).
  ME3's line visibility tracks counted (about 287 in 50 conversations hide people), not held:
  owner question 6. Teleports of a person in view next on all three (section 7 there).
- **Done since (lane ME1CONT, 2026-11-30, [research/69](../research/69-conversations-everywhere.md) item 49):** ME1 runs the
  continuity layer and the walking rule through the shared core, ME1's adapter in `game/ConversationContinuityLe1.inc` and
  `game/ConversationWalkLe1.inc` (`engine/ScenePose` on LE1 too; the core's new `cw::StepPlaceGlide` and `cw::InViewCone`): the
  property (`pose-jump` in ME1's live audit, summary and records), the pose blend and root lock, keep-in-place's facing through
  `cw::StepSceneFacing` (kept, the camera's cheats dropped, held, out of sight, eased; ME1's re-face and way home on top), ME1's
  accepted placements glided in view (`worldPlaceGlide`, ME1's own key), stage marks taken out of sight; the walking rule
  (`cw::DecideWalk`'s holds, the circle following a walk-and-talk, the script's triggers only, closed doors, the floor of actors,
  people clear of the eyes, the walk audit on ME1's records). V on ME1 by script (the fake headset, each scene off and on in one
  launch, four scenes): Benezia's death 3 pose jumps in sight to 0 (a 3.01 m pelvis jump 3 s into a line drawn as a 0.35 m blend),
  Anoleis, Wrex at Fist's and Avina 0 and 0; the guard held in every play; the census checked against ME1 for the first time (the
  standing people's pose pops within 5 cm, 3 of 4 facings within 5 deg, a seated Anoleis's pops false alarms, Wrex at Fist's pawns
  hidden and not measurable). The sequels' objects unchanged; the headset check owed; the keys wait for the
  owner's yes (docs/systems/conversations-world.md "Continuity and the walking rule on ME1").
- **Done since (lane WALK2, 2026-11-30, [research/le2-conversations-in-world.md](../research/le2-conversations-in-world.md)
  section 23):** the walk's guard and its own audit are one for the three games (the ledger's fork closed): the rules in
  `core/vr/WalkGuard` (unit-tested against both old copies, 40,000 random steps, 0 mismatches), the engine side `game/ConversationWalk`,
  the adapters `game/SequelWalk.inc` and `game/ConversationWalkLe1.inc`; and the ledge's edge: a step stops before the drawn eyes can
  reach over a drop (`a drop just ahead`; `walkguard ahead on|off`; the audit's `walk-eyes-over-drop`). By script: ME1's Anoleis
  walked through the shared guard (5.99 m, its audit clean), ME2's Miranda walked the same with the fix on and off (3.27 and 3.29 m,
  no stop, the audit clean); the ledge itself only synthetic so far (Wrex at Fist's read Shepard as seated in both launches, ME2's
  path had no drop). Left: a ledge in the game (ME3's Avina platform next), Anoleis's step under ME1's trailing eyes (the eyes'
  height, an owner's question), the headset.
- **Done since (2026-12-03, the owner's report 2026-11-29-204442):** a conversation the load guard left on the 3D screen goes into
  the world once the world is settled (core `cw::DecideAfterLoad`; `[Cinematics] worldAfterLoad`), ME2 and ME3 alike; a seat cut
  that moves the view under 2 cm makes no dip. V on ME2 by script: Lazarus's shuttle after Miranda's talk and its movie, seated in
  first person 2 s in (docs/systems/conversations-world.md "The screen to the world after a movie"). ME3's rides after a movie not
  run; the headset check owed.

- 2026-12-12. T49 attention now uses the same mobility and role decision for live player attention, the audit and the forecast.
  [Evidence and remaining checks](../research/normandy-debrief-height.md#attention-across-scenes). No change to cinema defaults.

#### T50 Audio: two ears, and sounds placed where they are [G37, G38]
- **State:** LE1 done · LE2 n/a (two ears) / build (placement) · LE3 n/a / build (audit 2026-11-27)
  Before: LE1 done · LE2 check first · LE3 check first
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** answered:
  `MassEffect2.exe` and `MassEffect3.exe` have no OpenAL32 reference and carry Wwise strings (checked 2026-11-27), so OpenAL
  Soft is n/a on both; the sound placement (G38) is missing, on Wwise, with no design yet.
- **Reopened 2026-12-13 (the owner wants two-ear audio on ME2 and ME3):** both exes export Wwise's API by name (308
  `AK::SoundEngine` functions: `SetBusConfig`, `SetPanningRule`, `Query::GetListenerPosition`, ...), so the sequels get it by
  virtual speakers: Wwise renders 7.1.4 to an endpoint we present, OpenAL Soft's loopback device binauralizes it.
  [research/131](../research/131-sequel-3d-audio-wwise.md) is the plan, steps 1-7 (step 1 a probe run). Open as [issue 9](https://github.com/dnehring/MEVR/issues/9) (the owner, 2026-12-13: parked, not now).
- **Lives in:** `plugin/OpenAlSoft`, `engine/VoicePlace`, `game/SoundPlace`; the sequels' renderer (research/131) not yet.
- **Left:** research/131 steps 1-7; placement (G38) after its step 1 says whether Wwise already places the voices.
- **Who:** nobody yet.

### Shipping

#### T51 Our ASI loader [G46]
- **State:** LE1 done · LE2 verify · LE3 verify
- **Lives in:** `src/loader`.
- **Built (0.4.0, 2026-11-20):** the launcher's autoboot starts `-game 2` and `3` too (`BootFromLauncher` with
  `launch::GameArguments`, `GameFolderName`, `GameExeName`; `kOurLauncherBoots` all three), so Setup's Launch asks Steam for
  `-applaunch 1328670 -game <n> -autoterminate` for every game. The arguments are LEBinkProxy's behaviour (research/33
  section 2), unit-tested, never seen starting a sequel.
- **Left:** every sequel run so far used LEBinkProxy: one run per game with our `bink2w64.dll` in its Binaries, and one
  Launch per sequel through our launcher loader (its log `Game\Launcher\Logs\MEVRLoader.log`: `-game 2: started Mass Effect 2`).

#### T52 Setup, report a problem, the release package, the campaign pass [G47]
- **State:** LE1 done · LE2 verify · LE3 verify
- **Lives in:** `src/install`, `tools/setup`, `plugin/ReportRequest`, `tools/package-release.ps1`.
- **Built (2026-11-16, [research/33](../research/33-installer.md) section 17):** one installer, the game a parameter
  (`install/Game.hpp`): install, Repair, the VR settings, launch, report and uninstall byte for byte for each game, its
  own manifest per game; `MEVR-Setup --for LE2`; the window's game switcher; `ReportRequest` in every host. Tested on
  fake games only (`tools/setup/test-fake-game.ps1`); ME1 byte for byte as before. **Not offered:** one switch,
  `package-release.ps1 -Games LE1,LE2` (the payload and `MEVR-Setup.ini [Setup] games`), the owner's call.
- **The moving bodies (2026-11-20, research/33 section 18):** every game's install builds the rigged bodies (and Miranda's
  hair on ME2 and ME3) from the player's own files with `payload\rig`'s `mevr-rig bodies` (`install/Bodies`; tools/rig/README.md
  "The players' build"), the packages in `CookedPCConsole` with TOC entries on the record; Repair, Uninstall and Optional
  content cover them. Fake games and a scratch root with copies of the real packages; [verify] a real game folder.
- **Left, ME2 and ME3:** an install, repair and uninstall of each on the real game; the launcher's own loader starting
  `-game 2` and `3` (T51: `launch::GameArguments`, then `kOurLauncherBoots`); the voice files and OpenAL Soft for the
  sequels. The package refuses a sequel that links LExSDKv2 (T04). The campaign and DLC exception register
  ([le2-validation-coverage.md](le2-validation-coverage.md); LE3 plan "Fixture and evidence matrix").
- **Offered since 0.4.0** (the owner, 2026-11-20: "a new release version to allow people to try the alpha for Mass Effect 2
  and Mass Effect 3"): the release is packaged with `-Games LE1,LE2,LE3`.
- **Audit 2026-11-27 (lane BETA1):** the install on the real ME2 and ME3 seen (2026-11-22; 2026-11-26, the manifest's
  `installedAt`); Repair and Uninstall on a real sequel unseen; **`--launch`'s stale Steam pid fixed (lane BETA2, 2026-11-27,
  research/33 section 19):** the Steam check takes `ActiveProcess\pid` only when it is a live `steam.exe`, else any live
  `steam.exe` of the session (`launch::FindSteam`, unit-tested with fake process queries; it failed on ME2 on 2026-11-21).
- **Waits for:** T51's real-game check (Launch without the picker, built); T04 landed 2026-11-16 (a monolithic sequel build links no LExSDKv2). **Who:** the campaign pass: nobody yet.

#### T53 Crash reports and a safe quit [G48]
- **State:** LE1 done · LE2 done · LE3 done
- **Lives in:** `plugin/CrashBreadcrumbs`, `plugin/KeptLocks`, the ExitProcess hook.
- **Done (lane AU4, 2026-11-18):** `KeptLocks` in every host; the sequels' `[EXITKILL]` hook hands the quit to ours
  (`MevrSeams::HostEndsProcess`: before, it terminated first and our exit line, `NoteProcessExit` and the kept locks' summary
  never ran). Console quits: ME2 `41 deletion(s) of the game's static locks skipped`, ME3 `47`, no `crash-exit.txt`.
  ([the gotcha](knowledge/gotchas/quit-time-fault-in-a-deleted-lock.md))
- **Triaged (lane BETA2, 2026-11-27; the audit's B9):** ME2's two crashes of 2026-11-26 in the Lair, both on the Skycar lane's
  development runs ([docs/le2-skycar-research.md](le2-skycar-research.md) "Two crashes of 2026-11-26"): 20:22 the game's own
  load of locally rebuilt chase packages (the lip-sync experiment, since restored); 21:05 `UWorld::SpawnActor` writing into a
  level with no actor array, on a Spawn the mod called from its tick (the module unresolved: that hot-reload generation's PDB
  was rebuilt over). **Left:** the run that names the caller (`mevr calltrace 600 spawn` on the same steps).
- **Done (lane BETA4, 2026-11-27; development hosts only, every game):** a hot-reload generation keeps its PDB:
  `plugin/ModLoader` copies each into `%LOCALAPPDATA%\MEVR\shadow\<GAME>MEVR_mod.<launch>.g<N>\` (the image under the name a
  crash report's module column shows, the PDB under the name the image's CodeView record gives, `generation.txt`), keeps the
  newest 3 per game and every one a crash report names (`core/ShadowGenerations.hpp`, `tests/ModReloadTests.cpp`), and
  `tools/le2-halcyon-run` keeps each launch's logs and crash reports in `<session>\logs\launch-<request>\`
  (`Save-RunLaunchLogs`, test-session.ps1). The players' monolithic build has no hot reload: its code is unchanged.

#### T54 Scene actions: the player performs Shepard's scripted hand action
- **State:** LE1 n/a (no scene; adapter wired, never acts) · LE2 in progress (Kasumi's bar: taken, drunk, put down, the end at once;
  the glass not moved, no surface traced; the matinee's first frame leans Shepard) · LE3 in progress (the drink, the timeout, B and the
  knock-out end to end on the fake headset, the end at once)
- **Lives in:** core `core/vr/SceneAction` (the phases, the mouth gesture, the lookup) and its generated table
  `core/vr/SceneActionTable.inc` (`tools/scene-actions.py` over the hands census, research/74); `game/SceneAction` with
  `SceneActionSequel.inc` / `SceneActionLe1.inc`; the sequels' moments (`game/SequelConversationWorld`: `Moment()`, a claimed
  matinee held at once, the arms the controllers' while an action owns them). [research/75](../research/75-scene-actions.md).
- **Why:** the owner, 2026-11-20 night, of Purgatory's drink: "We pick it up ourselves through the model. There's no animation.
  We pull the drink up to our lips"; "an interaction system to allow this to scale".
- **Done (lane ACT1, 2026-11-20):** the table (50 drink rows rated high, 2 enabled: Purgatory, Kasumi's bar), the core and its
  tests, the module, `mevr action`, `[SceneActions]`; ME3: offered, taken, drunk, put down by a replay; the shared black rule reads
  the script's `BioSeqAct_BlackScreen` on the sequels, so the pass-out's booth walk takes the view with him.
- **Done (lane ACT2, 2026-11-20 night):** the owner's rule ("Shepard's animation" never plays in first person, research/75
  section 0): no authored phase, every end (put down, B, `offerS` 20 s) the matinee played through to its end in one tick (`PlayRate`
  1000, its `Completed` firing: the drink counts, the cinematic mode ends, the knock-out's black and booth walk); the glass on the bar
  within reach (`reachM` 0.50, `sideM` 0.10; else the bar's edge nearest the reach), put down on the bar where the hand lets go and
  left there; `make-action-recording.py --yaw/--pitch`. ME3: all four runs; ME2: drink, timeout, B.
- **Left:** the headset (notes/headset-checklist.md); ME2's trace under Kasumi's glass (nothing hit, research/75 section 10) and her
  matinee's first-frame lean (the rule's conflict, with the audit lane's moments); the owner questions research/75 section 11 (the
  bar's edge 1.08 m away on ME3; a refused drink counts); the other kinds (press, take, give, salute, handshake: research/75 section
  5); conversation lines (a line's pause unproven).

#### T55 No authored Shepard in first person: the player's base pose (rule 33)
- **State:** LE1 Phase 1 built · LE2 Phase 1 built · LE3 Phase 1 built (audit lane AUD1; Phase 1 lane NAS1, 2026-11-20; Phase 2
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** Phases 1-3 built, the base
  pose on; the cast animation still plays on the first-person body on every power (ME2: the torso or the right arm in front
  of the eyes, 0.3-0.5 s; ME3: the right arm leaves the rifle and sweeps across the view, 0.2-0.8 s; research/86 section 10,
  2026-11-24): beta blocker B5.
  built, `[Body] basePose` on by default, lane NAS2, 2026-11-21); Phase 3 items 16-17 built on all three (lane NAS3, 2026-11-21)
- **B5, the cast off the drawn body (lane BETA10, 2026-11-28; [research/76](../research/76-no-authored-shepard.md) section 14):**
  closed in code and on the fake headset, the headset's look left. ME2's cast (`PowerAdd` over `BioAnimNodeBlendByPower`) moved the
  Camera bone 1.4 m back and the camera hangs on it; ME3's (the `Custom_*` slots) carried the rifle 68 cm off the hand; and the base
  pose was never applied in a fight (the armour built at run time, the gun never put away). Built: the cast cover
  (`game/PoseCovers` `CoverOwner::Cast`, `mevr pose covers cast`; ME1 and ME2 the power nodes onto Idle, ME3 the slots onto Source
  while a power's action runs) and a borrowed base for a mesh with none (`game/BodyBase`, `mevr body base borrow`); the measure
  `skeleton-audit.py --still --arms --cast` (the Camera bone, the gun in the hand). Over the cast: ME2 the Camera bone 141 cm to 0.34,
  the chest 25 cm to 0.00; ME3 the chest 13 cm to 0.00, the gun 68 cm to 0.00; the projectile at the same moment. ME1 the same
  rule (its `Power` node): Throw's gun 12.8 cm in the hand to 0.00, `BioPawn.ReleasePower` still at 0.57-0.60 s.
- **Lives in:** [research/76](../research/76-no-authored-shepard.md) (the audit table: 28 places; ME1 22, ME2 25, ME3 25);
  to build: core `core/ik/BasePose` (a still pose per skeleton and mesh, applied under the existing solvers), the writer
  stage `BasePose` and a published `AnimatedPose` in `engine/BonePose`, `[Body] basePose`, `mevr body base`; Phase 1's
  edits in `game/SequelConversationWorld` (the arms), `game/ArmIk`/`game/BodyFollow` (the legs stand in every held scene,
  every game), the player's look-at chain, the sequels' start and stop steps.
- **Seen 2026-11-24 (research/86 section 10, the VFX audit):** the cast animations still play in first person: on ME2 the torso
  (Pull, Warp, Reave, Singularity) or the right arm (Throw) comes in front of the eyes 0.3-0.5 s into a cast, and the power's
  projectile leaves from there; on ME3 the right arm lets go of the rifle and sweeps across the lower view (0.2-0.8 s).
- **Why:** rule 33. Arm IK owns the arms on every game; what the player still sees authored is between the hands and the
  floor (the idle's foot slide, the run's bob, the combat stance and the draw, fire, cast, reload and melee additives, the
  legs in every scene) and, in the sequels' held moments, the arms themselves (FPC8's `ik::scene_hands`).
- **Order:** research/76 section 4: Phase 1 (cheap, the rule's own: the sequels' moments' arms the controllers', the legs
  standing in scenes, the look-at chain, the sequels' start steps, ME2's cutscene stand-in [verify], scene actions' cancel
  after question Q5) · Phase 2 (the base pose, its readers, the measure `skeleton-audit.py --still` and the scene audit's
  `authored-motion`) · Phase 3 (after the owner's answers: the walking legs, seats, whole-body traversal, what others do to
  him, no controllers).
- **Waits for:** the owner's answers below (Q1-Q6, assumptions 1-2) for Phase 3; nothing for Phases 1 and 2. Lane ACT2 owns
  `src/game/SceneAction*` (Q5's change is theirs).
- **Phase 1 (lane NAS1, 2026-11-20 night; research/76 section 8):** items 1-4 built on every game they apply to and checked in
  the game: the sequels' held moments' arms the controllers' (FPC8's scene hands only `mevr convo headdrive arms blend|carry`),
  the legs standing under the player in every held scene (ME1 too once a moment's view rejoins him, its own commit), the
  player's own look-at chain composed at strength 0 in first person (ME1 too, its own commit) and the sequels' explore
  start, stop and skid steps composed onto the run and the idle (`game/PoseCovers`, `engine/bone_pose`'s pose covers). Item 5
  (ME2's cutscene stand-in): not seen drawn in the player's view, no hide built. Item 6 (Kasumi's first frame): the body under
  the view from the first write. Item 6 of research/76 section 4 (scene actions' cancel) waits for Q5.
- **Phase 2 (lane NAS2, 2026-11-21; research/76 section 9):** `core/ik/BasePose` (unit-tested), `engine/BonePose`'s base stage
  after every sample of the animated pose (`AnimatedPose`, `AnimatedHead`, `AnimatedHands`, `UnscaledBody`: the readers keep the
  animation's), `game/BodyBase` (each skeleton's standing frame learned from the game's idle and saved per mesh; the drawn grip
  learned per weapon; an ARDY clip over it by `[Body] baseClip`, none generated yet), Q6's arms at the sides, the measure
  (`skeleton-audit.py --still`, the scene audit's `authored-motion`). `[Body] basePose` on by default since section 9.6's
  verdict (all three games measured); `[Body] baseMovingLegs` is the one switch for the legs while the stick walks him (the owner held Q1: `animation`, the
  legs as before). Not built: C1 (the anchor still hands the body back to the animation), C3 (the Mako's torso).
- **Phase 3 items 16-17 (lane NAS3, 2026-11-21; research/76 section 10), the owner's Q3 (a) and Q4 (a):** held scenes where
  someone acts on him go to the 3D screen by a table generated from the census's `other-actor` kind (`tools/acted-on-scenes.py`,
  `core/vr/ActedOnTable.inc`, ctest `mevr-acted-on-table`; conversations whole: ME1 15 newly, ME2 65, ME3 122; level matinees ME1 4,
  ME2 17, ME3 61 in the table), every game (ME1 its own commit); a knockdown on foot hides the body under a dip with a pulse in
  both hands (`core/vr/Knockdown`, `game/Knockdown`, the dip through the traversal cue's blink, LE1's host draws it too); ME3's roll
  from A refused on foot in VR (`game/Le3Traversal`); heavy melee checked opt-in. ME2's vault and ME3's ladders through the base
  body are a later lane's (Phase 2 is in).
- **The walking legs' option (lane STEP1, 2026-11-21; [research/79](../research/79-stepping-legs.md)):** `[Body] baseMovingLegs =
  steps` (all three games, off by default, the owner's comparison): procedural stepping legs ported from RenIK (MIT) into
  `core/ik/Stepping` (unit-tested), the base pose's legs placed by leg IK (`engine/BonePose` `Leg::steps`, the body coming down
  for the feet's reach), fed by `game/BodyBase`; `mevr body base legs steps|animation`, `mevr body base steps [trace <s>|reset]`;
  the check `tools/le2-halcyon-run/steps.ps1`. Waits for the owner's headset comparison (notes/headset-checklist.md).
  Lane STEP2 (2026-11-21, research/79 section 6.4): ME3's 70 cm ankles were the floor trace answering its own start (a trace
  begun inside a mesh: no floor; a floor past a step up or down refused in the core); the planted feet drawn one tick's mesh
  move ahead (`ik::stepping::InNextFrame`: the feet sent in the frame the mesh moves to); feet out of the straight legs' reach
  (`Inputs::reach`: the stride kept within it). Measured per tick with `tools/steps-audit.py`.
- **Phase 3 items 15-16, seats and whole-body traversal (lane SEAT1, 2026-11-21; research/76 section 11), the owner's Q2 (a) and
  Q3 (a):** a seat is a place on every game (`cw::StepSeatPlace`, unit-tested: nothing moves while he sits down, then the view
  goes to his seat in one move under a dip at the player's own seated eye height, `cw::SeatScale`; getting up the same way back;
  the seat's frame `ik::base_pose::Seated` with `Weights::rootPlace`, taken by `game/BodyBase` from the pose the game sat him in;
  the body follower neither slides, turns nor crouches the seated body); ME1 its own commit; `mevr convo seat follow` the broken
  run. ME2's vault (`traversal::FloorMoving()`) carries the base body under the level view with the legs tucked toward the pawn's
  floor (`Leg::floorZ`), first person throughout; `mevr body base traversal off` the broken run. ME3's ladders: the same path,
  no fixture in reach (the staged ladder request was never run). In the game (research/76 11.5): ME2's vault (the upper body
  still through the climb, a 0.1 s bend at the landing left); ME3's knock-out drink seats Shepard on the floor where he wakes:
  one move down 0.96 m and one up 0.95 m, his legs the seat's frame, the hands on the controllers, 0 findings. No ME2 seat
  reached.
- **One seated body for the Mako and every seat (lane SEAT2, 2026-11-21; research/76 section 12), the owner's report and decision
  the same day** ("my body didn't correspond to my head, it was using Shepard's sit"; "leverage how we're sitting in the Mako"):
  `core/ik/SeatedBody` (unit-tested): the Mako's hip slide (`SlideBack`, PlaceDriver's formula, bit for bit), a game's seat
  (`PlaceHips`: the hips at the seat's place and height, moved only as far as the spine needs to reach the player's head pivot)
  and the seated legs (`SeatedLeg`: chair, folded, hanging); through `TorsoGoal::seated` (the lean refined to the head pivot),
  `engine/bone_pose` `Leg::seated`, `base_pose::Seated` keeping only the root's place from the game's sit
  (`Weights::feetOnFloor` off). Every game; ME1 its own commits (the seat serial). The measure: `hands.seat` in records and
  snapshots, the log `arm IK: seated:`.
- **Who:** Phase 1 lane NAS1 (done); Phase 2 lane NAS2 (done); Phase 3 items 16-17 lane NAS3 (done); the stepping legs lanes STEP1
  and STEP2 (done); Phase 3 items 15-16's seats and vault lane SEAT1 (done); the seated body lane SEAT2 (done).

#### T56 Per-eye depth for the runtime's reprojection [R36]
- **State:** LE1 verify (a development spike, off by default: both eyes' depth aligned (0, 0) on the fake headset, the headset
- **Audit 2026-11-27 (lane BETA1, [the beta workstream](knowledge/workstreams/sequels-beta.md)):** seen on the fake headset
  on both sequels (ME2 aligned (0, 0); ME3 at the Citadel's airlock, 4333801f; research/80 sections 12-13), off by default:
  no longer "built, not run".
  judgments left; the split of lane DEP4 to be shown unchanged, research/80 section 8.0) · LE2 verify (lane DEP4, 2026-11-21:
  built, not run; research/80 sections 8.1 and 11) · LE3 verify (lane DEP5, 2026-11-21: the same capture, built, not run;
  research/80 sections 8.2 and 13)
- **Lives in:** core `core/vr/DepthLayer` (the range, gate, compose, resample, the pair latch `PairLatch`, `SourceFits`,
  `ChooseSequelSource`), host `plugin/DepthLayer` (the shared module) with each game's capture behind `plugin/DepthCapture.hpp`
  (`DepthCaptureLe1`, `DepthCaptureSequel`), RenderLevers' depth taps; seams `MevrSeams::DepthLayer*`, `SceneDepthClear`,
  `FirstEyeColourCaptured`. [research/78](../research/78-depth-layer.md) (ME1), [research/80](../research/80-depth-layer-sequels.md)
  (the sequels: the guide and section 11, what was built).
- **Why:** the owner, 2026-11-21: depth for Meta's ASW 2.0 and Virtual Desktop's runtime (research/78 section 1).
- **Order:** research/80 section 10: LE1's split shown unchanged first, then ME2, then ME3. Off by default on every game; a
  players' default is the owner's call after the headset (research/78 section 10).

#### T57 One traversal system: ladders, mount and fall, the hands against the world [Forks 4; G59; new rows "Traversal, ladders", "Traversal, mount and fall"]
- **State:** LE1 built U (the mount and fall observed through the one driver's ME1 adapter, `game/Le1Traversal.inc`: the floor
  lock's hold, the base body, the "Climb up"/"Drop down" cue; not run in a game: no save on this machine stands Shepard at a mount
  volume) · LE2 n/a for ladders (none in the game; its vault and climb are T33's, not yet moved onto the climb adapter: Forks 4)
  · LE3 V on the fake headset (lane TRV3, 2026-11-26, research/81 section 8): a grip on a rung starts the game's own climb under a
  dip, the pawn's time dilation 6 runs it in 0.5 s instead of 3.1 s (the pace seam measured), up by a replayed hand, down from the
  landing, refusals by the game buzzed; the gap jump observed (unseen: no jump node on the fixture)
- **Lives in:** [research/81](../research/81-traversal-system.md) (the census, the reuse map, the design, the build order; section
  8 the build as an implementation guide, 8.6-8.7 the runs): `core/vr/Traversal` (`Route`, `RailAbove`, `ClimbHands`, `ClimbPace`,
  `ClimbPhase`, `Dip`; `Kind` MountUp, DropDown, GapJump), `core/ik/HandContact` (`Rung`, `Rail`, `Ledge`, `WorldCapsule`, `Pin`),
  **`game/TraversalClimb`** (the one climb driver over a `climb::Adapter`), ME3's adapter in `game/Le3Traversal.cpp`, ME1's in
  `game/Le1Traversal.inc`, `game/WorldTrace`; the check `tools/le2-halcyon-run/ladder.ps1`; `[Traversal] climb = dip | paced |
  ride | use` (dip by default), `railAboveM`, `dipPace`, `dipMaxS` (research/81 section 8.2). Census: `conversation-scan
  <BioGame> <out.jsonl> --traversal-census --game LE1|LE2|LE3`.
- **Why:** the owner, 2026-11-21: "For ladders we may need to make an actual physics/collision system. Similar to vaulting I
  assume. Ensure that we maintain the build once/reuse"; then "I'm curious if we need to grip the ladder and then it would do the
  fade transition. It just needs to feel natural."
- **Found (research/81 section 1):** ME1 491 mount and fall volumes in 36 packages (A's tap: `TryFallOrClimb`), no ladders; ME2 no
  ladder class (scripted ladders are scenes), vault 9,036 slots, climb 2,301; ME3 129 campaign ladders in 77 packages (2-15 m,
  median 5 m) whose middle is the game's own procedural move (not root motion), started by the stick pushed into them every
  `PlayerTick` [verify in VR], gap jumps (319 nodes) unobserved by `Le3Traversal`, Comfort's and ViewLevel's ladder test
  (`PHYS_Ladder`) missing ME3's (`PHYS_Flying`).
- **Order:** research/81 section 4: the census in the game and the pace seam (`Actor.CustomTimeDilation` on the pawn during a
  climb) measured first; the core; ME2's vault on the adapter, unchanged (`vault.ps1` 3 of 3, the same numbers); ME3's ladders
  with option (d) (a grip, a dip, the game's climb fast under the black), then (a) (hand over hand) behind `[Traversal] climb`;
  ME1's observer; the cover top as a collider and the brace; ME3's gap jump; traced world geometry last.
- **Closes when:** an ME3 fixture climbs a ladder up and down by a replayed grip with each `climb` setting (done for `dip` and
  `ride`; `paced` not yet seen pulling), ME2's vault check unchanged once it moves onto the adapter (Forks 4), ME1's mount observed
  with the floor lock's hold in a game, and the headset (notes/headset-checklist.md "One traversal system").
- **Left:** `paced`'s pin (`PinnedWrist` in `engine/BonePose`, not wired: the exact pace keeps the hand on its rung without it) and a
  replayed pull; ME2's vault onto `climb::Adapter` (research/81 section 3.5) with `vault.ps1` before and after; ME1's mount run (a
  save or a level open at a mount volume, e.g. Feros `BIOA_FRE34`, and the owner's installed build put back after the run); the
  vault's brace (D8) and traced world geometry (D7 (b)); the feet on the rungs (D9 (b)). **Who:** lane TRV3 (2026-11-26) built
  research/81 steps 1-3, 5, 6 (ME1's observer), 8; TRAV1 the census and design; TRV2's core. Lane BETA7 (2026-11-27, T33): ME3's
  double A next to a ladder leaves it to the grip whenever `[Traversal] climb` isn't `use` (`vr::traversal::DecideDoubleTap`'s
  `LadderByGrip`, logged), so the double A and the climb driver never start the same ladder; `me3-crossings.ps1 -Ladders` runs
  `ladder.ps1` at the first hours' 7 required ladders.
- **Answered 2026-11-21 ("All recommendations") and 2026-11-27** (from the landing, the ladder's head and its rails 1.0 m above
  the landing both take a grip: "Both").

#### T58 Level cutscenes in first person: a treatment per kind, the footage at half rate [G36]
- **State:** LE1 census done, treatments designed, half rate built · LE2 half rate built (the shared seam) · LE3 half rate built;
  the treatments wait for the owner's choice (lane CUT1, 2026-11-22)
- **Lives in:** [research/85](../research/85-cutscene-treatments.md) (the census, the treatments, the half rate);
  `tools/cutscene-census.py` over the hands census's scene records (`conversation-scan --hands-census`: director cuts, move and root
  places, the actors' placed locations, what follows a matinee out of its sequence); the half rate: the mods' `StepFootage`
  (`game/ConversationWorld`, `game/SequelConversationWorld`), `conversation_world::State::holdPad[2]` ("footage"),
  `MevrSeams::FootageSources` in the three renderers, `plugin/FootageHold`, `vr::cine_screen::FootageHold`; `[Cinematics] remoteRate`.
- **Why:** the owner, 2026-11-22: the Eden Prime footage "viewed in game", scenes "just cut, like when we meet Ashley ... a quasi
  random encounter", enemy entrances with no narrative value, and "the video footage ... at half the frames as the game".
- **Found:** 228 level cutscenes in ME1: story 102, transition 73, flavour 40, remote footage 13; Shepard's authored animation in
  87. The comm room's transmission is filmed in the comm room (the Eden Prime footage is Bink video on its view screens), Ashley's
  introduction in front of the player: neither is remote footage once Shepard's parking place is not followed (research/85
  section 2). The game's own skip (`SFXGameModeCinematic.SkipCinematic`) is refused where the cutscene's cinematic toggle says
  `bDisableCinematicSkip` (Therum's dropship).
- **Order:** the owner's choice per kind (research/85 "Questions"); then skip with effects kept for flavour (a skip of our own where
  the game forbids it), the window in the room for remote footage if chosen, Ashley's live encounter as a prototype behind a
  setting; ME2 and ME3 censuses with the same tool.
- **Closes when:** each kind's chosen treatment runs on its census's sample in the game with the level working after it (enemies
  fighting, the next script event, a save loading), and the half rate is seen in the headset.
- **Who:** lane CUT1 (2026-11-22).

#### T59 Power VFX: our renderer for what the player casts, the games' own for the world
- **State:** LE1 design · LE2 design · LE3 design. The census and feasibility are done (research/86). The first kit, Biotic Charge's dash: `core/vr/VfxDash` (unit-tested), `plugin/VfxDraw` (bloom, distortion, light on the room), `mevr-vfx-preview` (research/86 sections 9.5-9.6); in ME2's eyes through `plugin/Vfx` at `MevrSeams::EyeEffects` with HostServices v45's feed from `game/PowerVfx` (seen on the fake headset with `mevr vfx dash`; research/86 section 9.7); the eye's depth in normal play (the depth layer's capture-only mode), the landing as a burst at the game's impact and the body's projection with echoes (sections 9.8-9.9, seen in ME2); a real cast on a Soldier given the Charge, the game's effect and ours frozen at the same moments (section 9.10, which also fixed the hand wheel's Charge: it takes the game's selection, now the lock's target for the push); the player's move as a dash, the view swept to the landing in a biotic tunnel before the game's teleport (section 9.11, seen in ME2; the owner's choice, one behaviour). Since section 9.12 every renderer calls `EyeEffects` for its head-tracked world eyes (never the 3D or a head-locked screen): ME3 after each eye's copy as ME2, ME1 at its submit for the Stereo 2 pair it keeps acquired while an effect runs (`EyeEffectsWanted`; ME1's pose tag is chosen after the copies); the test dash seen in both eyes of ME3 and ME1 on the fake headset. Not yet: a humanoid target with the eye's depth, ME3's Charge feed and its view's sweep (`ViewMoveOffset`), ME1's power-wheel feed and its depth, the headset. **The audit** (research/86 section 10, 2026-11-24): every biotic of the three games cast and frozen at the same moments in both eyes (`tools/power-vfx-audit.ps1`, `mevr powerwheel freeze`). Both eyes agree everywhere. ME1 flies nothing, and its framebuffer effect fills the view (pink flecks, a grey haze). ME2's projectiles leave Shepard's animated chest or right hand, which the cast animation brings in front of the eyes, and Throw's refraction sphere passes just in front of them. ME3's start at the tracked hand, but Shockwave and Warp white out most of the view up close. **The bolt kit** (shape A: Throw, Pull, Warp; research/86 section 10.6): `core/vr/VfxBolt` (unit-tested), seen offline with `mevr-vfx-preview --bolt throw|pull|warp`. **In the games** (research/86 section 10.7, 2026-11-24; `[Vfx] bolt = 1` by default since the owner's yes the same day, section 10.8: the sequels' depth taps at attach, the renderer warmed once at load): HostServices v48 `setVfxBolt`, every effect's colours in one pass (`Frame::palettes`), `game/PowerVfx`'s feed from the power wheel's casts; ME1's bolt arrives at the game's release, the sequels' ride their own projectile (ME2's `BioActivePower.SpawnProjectile`, moved to the palm; ME3's `SFXPowerCustomAction.ReleaseProjectilePower`), the hit their `Explode`; real casts of Throw, Pull and Warp frozen in both eyes on all three games on the fake headset. **Round cover, automatic** (research/86 section 10.10, the owner's "focus on automatic", 2026-11-24): `core/vr/PowerArc` (unit-tested) finds the gentlest clear curve from the palm to the target (left, right, over, hooking in late), `game/PowerArc` traces it and on the sequels steers the game's projectile along it (its own seeking off for the flight); the bolt draws the curve; a lock survives cover 3 s and a push with nothing locked seeks within 25 degrees; **enemy first** (section 10.11, the owner's yes the same day): every aimed power, target or place, takes the lock, else the sought enemy, else a place power's spot, and the marker shows that target before the push (one behind cover with a look of its own). The hidden-enemy fixture `tools/power-arc-cover.ps1` (research/86 section 10.10.1) saw Throw, Pull/Lift and Warp seek an enemy wholly hidden from the hand, curve round its cover and take effect on all three games. Next: the headset, then the flashes kit. The QA system for class and power combinations on every game is its own session (research/86 9.10's grant is its ME2 start).
- **Lives in:** [research/86](../research/86-powers-and-vfx.md):
  - the power census (`conversation-scan --power-census`, `tools/power-census.py`);
  - the ten attack shapes;
  - the Jupiter's Stone inventory and its licences;
  - section 8, the prototype's steps.

  To build:
  - `core/vr/Vfx` (kits, a CPU simulation, emitters: sprite with SubUV, ribbon, beam, mesh, distortion);
  - `plugin/Vfx` (one shared host module drawing into each eye against `plugin/DepthLayer`'s depth);
  - a HostServices slot `setVfx` (events from the mod);
  - the mods' feeds (`game/PowerWheel`'s cast on ME1; the games' own power projectiles on ME2/ME3);
  - `tools/vfx-import` (baked flipbooks, meshes and curves from UE 5.8).
- **Why:** the owner, 2026-11-23: "we're going to need to likely build our own VFX for all of the abilities", from their
  UE 5.8 game Jupiter's Stone where it fits. Then "Both, host-led" for the route.
- **The owner's answers (2026-11-23, research/86 section 7.5):**
  - ours replaces the game's part where it draws;
  - the owner's assets come in as MIT;
  - a modern blend true to Mass Effect's design language;
  - **the first effect is the Biotic Charge dash** (ME2, ME3), from the owner's Resonance Blast.
  - 2026-11-24 (research/86 section 10): **the game's own Charge effect stays, and ours is an addition**; for Throw and Pull, "reference the vfx for mass effect Andromeda if the base game doesn't already have a good baseline to augment" (its look only); the audit first, then the bolt.
- **Order:**
  1. The core with an offline preview of the dash kit.
  2. The host renderer on the sequels (their depth capture: T56, built, not run).
  3. ME2's Charge feed, then ME3's.
  4. The bolt (shape A) on all three games (built 2026-11-24); the flashes; the other shapes.
  5. Native recolours of world effects where the owner asks.
- **Closes when:** each attack shape has a kit; the Charge's dash shows in both eyes at the right depth, occluded by walls,
  added to the game's own Charge (the owner, 2026-11-24); the frame cost is measured. **Who:** this session (2026-11-23).

#### T60 Temporal upscaling (the FSR 3 family) and faster picture verification
- **DLSS experiment, LE1.** The optional NGX D3D11 backend reconstructs the on-foot world for each logical eye.
  Its second mode uses Cheeky's fixed crop and compositor. Render-pair receipts, the hardware jitter check and
  the FSR 1 comparison are in [research/116](../research/116-dlss-super-resolution-and-foveation.md#native-stereo-sr-on-le1).
  LE2 and LE3 still need a verified per-eye render matrix and jitter at their own eye-copy seam.
- **State:** LE1 plan · LE2 plan · LE3 plan. Research done (research/83, its section 9 FSR 4; research/87 the shimmer measure);
  the plan is [docs/temporal-upscale-plan.md](temporal-upscale-plan.md). Development key `[Upscale] denoise` (RCAS's
  FSR_RCAS_DENOISE) built for research/87's sweep.
- **Lives in (to build):** the verification tools first (a host burst capture, `tools/shimmer.py`, `tools/upscale-ab.ps1`,
  `mevr-upscale-preview --temporal`); then `core/vr/TemporalUpscale`, `core/vr/CameraMotion` (shared with research/82), `plugin/TemporalUpscale`
  with a provider interface (FSR 2.2.1 on D3D11 first; FSR 3.1.6 through a D3D12 bridge only after the owner's decision),
  the jitter seams `MevrBridge::EyeJitter` (LE1) and `MevrSeams::EyeJitter` (`MevrMetricView.h`).
- **Why:** the owner, 2026-11-23: shimmer in the headset from textures and geometry; FSR 1's sharpening adds to it and no
  spatial setting fixes sub-pixel geometry or alpha-tested leaves (research/87); "plan on how we could implement FSR3 and faster
  mechanisms for verification".
- **Order:** the plan's section 4: P1 the tooling, P2-P4 the groundwork (jitter, camera vectors checked without FSR, history),
  P6 the ME1 stage, the owner's headset, then the decision, then ME2 and ME3. Off by default; FSR 1 stays the default.
- **Closes when:** the plan's section 1 gates pass on each game and the owner has judged it, or the decision at P8 stops it.

#### T61 QA combinations: any class, powers, equipped power, weapons and place on every game, without a hand-made save
- **State:** LE1 verify · LE2 verify · LE3 built. In the game 2026-11-23 (research/88 section 6): ME1 a Soldier given Throw cast
  it at a spawned hostile; ME2 a Soldier's save made a Vanguard (Charge rank 1 from the save, equipped) and an Adept; ME3 the fight
  quicksave made a Vanguard (Charge rank 4, equipped; the load reads ranks as 0, `mevr qa power` sets them), its cast not reached
  (no encounter after a load); ME2's Charge needs a non-drone target to be seen dashing.
- **Lives in:** `tools/qa-combos/` (`combo.py`: the spec, its validation, the per-game save adapters, the console lines and the
  check; `classes.py` -> `classes.json`, the classes' powers from the power census; `run.ps1`: the matrix runner; `specs/`,
  `matrices/`), `src/game/QaCombo` (`mevr qa status|power|rank`, every game), `tools/le2-save.py`'s encoder (shared by
  `tools/le3-save.py`), `tools/le2-halcyon-run/powers.ps1 -OnlyPower`. [research/88](../research/88-qa-combinations.md) is the
  guide.
- **Why:** the owner, 2026-11-23: "we need to build a system to allow us to have many combinations for all games to properly QA
  this" (T59's Biotic Charge needs a Vanguard; both ME2 careers here are Soldiers).
- **Per game:** ME1 the career's class, powers as bonus talents by the game's console, the level by `open`, the place by
  `le1-save.py`; ME2 and ME3 the class, powers, ranks (ME3's evolutions), mapped powers and place by the save, `mevr qa power` at
  run time; the squad checked only; weapons by the save's loadout, [verify].
- **Closes when:** one combination per game set up and cast in the game (an ME2 Vanguard's Charge, an ME1 Soldier's Throw, an ME3
  Vanguard's Charge), ME2's evolutions written, weapons verified. **Who:** this session (2026-11-23).

#### T62 Real hand collision: the model's surface and the world [G59; T57's D7 (b)]
- **State:** LE1 plan · LE2 plan · LE3 plan. Steps 0 and 1 (offline) built 2026-11-30, nothing in the game yet;
  [research/104](../research/104-hand-collision.md) is the plan and the implementation guide (sections 11 to 12 the results).
- **Why:** the owner, 2026-11-30: "my hand can go through any object and it breaks immersion ... the skeleton will block hands
  but the model itself is typically larger than the skeleton" (breasts, glutes, krogan). Today's contact (research/73) is a
  human's radius around each bone, the body mesh of pawns only, and walls for the hand that holds a gun only.
- **Lives in (to build):** the one core `core/ik/HandContact` (walls with an extent, `WorldFeel`, the hand's `Proxy`) and a new
  `core/ik/ContactShapes`; `game/HandContact` (people by tiers: shapes fitted to every character mesh from the player's game
  files by `mevr-rig contact`, run by MEVR Setup; else the game's own physics bodies; else today's capsules; every drawn
  component of a pawn, and scene people who are not pawns; the world by zero-extent lines from each hand kept as patches; the hand conforms: the palm turns flat, the fingers stop at and lie along the surface);
  `game/WorldTrace` `AlongPassing`; the bench `mevr-contact-bench` (how far a hand sinks into or stops above a model, per tier).
- **Per game:** the same module; the data file per game; which components a pawn draws is each game's ([verify], step 2.2).
- **Step 0 done 2026-11-30** (research/104 section 11, offline): today's capsules sink a krogan's chest 8 to 9.5 cm on average (half the walks miss it), an elcor 13.5 cm, a varren 6.4 cm; human rigs 0.6 to 4 cm (the asari's breast 5.3 cm); the game's physics bodies halve the creatures' error but are worse on humans; 26% (ME2) and 29% (ME3) of placed props say `CollideActors = false`; placed scene people who are not pawns exist on ME2 and ME3 (the Citadel crowds). **Later 2026-11-30** (section 11.1): the owner's human-female bust is 5.8 cm deep at the 95th percentile (glutes 18 cm) behind a 1.1 cm average; the six poses move today's error by under 1 cm (the coverage is the problem, not the joints); by name, ME1's collision-less props are light effects, ME2 and ME3 have a fifth of their walls, pillars, railings, windows and seats without collision (Q4: ME1 leave, ME2/ME3 P6, the owner's call). **Step 1 started** (section 12): `mevr-rig contact fit` (the largest sphere tangent to the skin that holds no mesh point, greedy cover, capsule merge: never outside the model) gets a 95th percentile of 1.8 to 2.2 cm on human, asari, krogan and turian (today 5.8 to 20.5), 0% missed, 300 to 1,000 capsules a mesh; `fit-all` writes one file per game from package lists (69, 132, 189 packages cover every character mesh); self-test passes. **Setup's step built, the game side built and run on ME2's fake headset (research/104 section 13): Miranda's rigged body on tier A, a palm touching 1.2 cm in; the fit takes 8 s, 80 s and 27 s on ME1, ME2 and ME3 (ships skipped), ME1 and ME3 not run in the game, tier B, scene people left. Step 3 begun the same day (section 14): each hand's reach line to the world, empty hand too, run on ME2 (a door held the gun hand 89 cm back, the left hand's line met it); the patch cache, the sweep, the feelers and the conforming hand (steps 3.1 rest and 4) are next.**
- **Order:** step 0 measures today's error and counts what lines cannot see (offline); 1 the fitter; 2 people in the game; 3
  the world; 4 the hand's proxy; 5 the headset. Replaces research/81's D7 (b) (a box trace stops on invisible volumes).
- **Closes when:** the bench's targets hold on the first table of rigs, a hand replay stops and lies flat on a squadmate's chest and hip,
  a krogan and a table on each game's fake headset within budget, and the owner's headset verdict. **Who:** unassigned.

### Closed (checks only)

| ledger row | what | state |
|---|---|---|
| R25 | the test loop: snapshots, recording, replay | runs on all three (ME2's `xrWaitFrame`/`xrBeginFrame` not wrapped: T07) |
| G42 | physical grenades | n/a on both sequels: ME2 has none, ME3's are powers (T44) |
| G51 | the reflection (mirror) fix | n/a wherever the host owns VR, LE1 included |
| G53 | the host/mod split, hot reload, HostServices | shared and verified on all three |
| G56 | the classic menu's VR hands tab and pointer | not ported: see [Dropped](#dropped-with-reasons) |

## The order

First what unblocks the most, then what the owner plays first: ME2's first release, then ME3's first proof, then the
rest in the order players would notice.

| # | Feature | Why here | Who |
|---|---|---|---|
| 1 | T01 the seam vocabulary | T02, T03, T13 and every new sequel seam wait for it | U1, started |
| 2 | T07 the perf probe on every host | nothing about sequel performance can be measured without it | PL, started |
| 3 | T02 one bridge, one overlay composition | every quad is wired three times until it lands | U2, after U1 |
| 4 | T03 one eye-image pipeline | FSR and the tonemap reach the sequels for free | EY, after U1 |
| 5 | T04 engine access, no LExSDKv2 | done 2026-11-16 but for a monolithic ME3 run: no players' build links it | nobody |
| 6 | T25 holsters, T26 the reload, T24 the sights | ME2's first release needs M3.3-M3.5; combat is what the owner plays first | C2 |
| 7 | T15 interrupts at Veetor (with T05's pre-Veetor save) | the last open check of M5 | nobody |
| 8 | T08 the render levers, `keepBoundShaderStates` first | the sequels render every frame twice | R2, R3, PL |
| 9 | T52 Setup for ME2 | built 2026-11-16 for all three, not offered (the owner's switch); left: a real-game install | T52 lane, done |
| 10 | T05 one runner, and ME3's combat fixture | every ME3 combat check waits for the fixture | nobody |
| 11 | T45, T44, T33, T11, T14: the game-side forks and defects | small, already taken | GF |
| 12 | T42 the galaxy projector | ME3 running (2026-11-17), then ME2 | GX |
| 13 | T21 arm IK across root-motion steps; T22, T23 on ME3 | ME3's first bounded proof: body, pistol, firing | C2 |
| 14 | T09 measure the sequels' stereo, then T13, T12, T18, T19, T28, T36, T50, T53 | cheap checks that decide whether work exists | nobody |
| 15 | T29 linear walking, T30 comfort, T31 cover | what a player feels in the first minute | nobody |
| 16 | T39, T40, T41, T37, T38 on ME3; T40 on ME2 | menus and HUD parity | nobody |
| 17 | T46, T47, T48, T34 | squad, voice, Thespian, melee | nobody |
| 18 | T10, T17, T16 | pacing, performance modes, capture plumbing unified | nobody |
| 19 | T35 the Hammerhead; T20 | later, by decision | - |

Items 5, 7, 9 and 10 have nobody and sit in the first ten: they are the next lanes to start.

## Shipping per game

**Status (the owner, 2026-12-06):** ME1 released (out of beta); ME2 beta; ME3 alpha, close to beta pending validation.
First-person conversations (T49) and first-person weapons and vehicles (the cockpits, ME3's mounted guns, T57's traversal)
are lanes of their own, apart from these labels ([ROADMAP.md](../ROADMAP.md) says the same to players).

### ME1

Shipped (0.1.0 onward). Its own product work is [ROADMAP.md](../ROADMAP.md) "Mass Effect 1: released", which this page doesn't replace:

| ROADMAP "Mass Effect 1: released" | where it touches this list |
|---|---|
| character shadows back in both eyes | T11's `LightEnvironmentShadows` and T08's replay matrices |
| standing still without swaying (`steadyIdle`) | T21; a headset check decides the default |
| first-person conversations (experimental) | T49 |
| performance in the heaviest scenes | T08 |
| code-signed downloads | T52 ([code-signing.md](code-signing.md)) |

### ME2: ships after M5 (rule 20)

M1 to M5 of the continuation plan make the first release; M6's modules follow it. What that release still lacks:

| needed | feature | state |
|---|---|---|
| M3.3 the gun in the hand: sights' mod side, the support grip seen | T24, T22 | build, verify |
| M3.4 holsters | T25 | build |
| M3.5 the reload by hand | T26 | later: off until its gesture is redesigned with the owner (2026-11-16) |
| M5.2 interrupts taken and missed at Veetor | T15 | verify (needs a save) |
| M7.1 a players' build without LExSDKv2 | T04 | build |
| M7.2 MEVR Setup for ME2, report a problem | T52 | verify (fake games only) |
| our loader seen working in ME2 | T51 | verify |
| first-person conversations in the world, experimental, off by default (rule 9, since 2026-11-19) | T49 | build, verify |
| M7.3 the headset pass | [Headset-only checks](#headset-only-checks) | the owner |

The ledger's blockers, in one place: Setup and report-a-problem are LE1-only (G47); both sequels' player builds still
link LExSDKv2 (G47, G50, G02); every ME2 run so far used LEBinkProxy, not our loader (G46). Whether the first release
also waits for life-size stereo or the render levers is [question 4](#open-owner-questions).

### ME3: the LE3 plan's gates

From [le3-port-implementation-plan.md](le3-port-implementation-plan.md) "Parallel execution and landing order" and L3-10:

1. **The first bounded proof:** the correct process and one host, a normal save load, a tracked body and pistol, firing,
   the shared menu and cinema input, one observed light melee. Done so far: the process, the load, the body, the menu.
   Open: the pistol, firing and melee, which all wait for a combat fixture (T05).
2. Then each of heavy and class melee, the reload, traversal, squad and powers, and the galaxy earns its own gate.
3. **Release (L3-10):** only the selected game's files touched, uninstall byte for byte, no LExSDKv2, a campaign and DLC
   matrix, Quest 3 through Virtual Desktop standing and seated, and performance results.

First-person conversations in the world (T49) are in ME3's release too since 2026-11-19 (rule 9), experimental and off by
default. ME3's release bar as written is higher than ME2's: see [question 5](#open-owner-questions). The same blockers apply (T04,
T51, T52).

## Headset-only checks

The list is [notes/headset-checklist.md](../notes/headset-checklist.md); this section only says where each sequel's lines
are, so nothing is written twice. Add a line there when you build something that needs the headset.

| what | where in the checklist |
|---|---|
| ME2: arms on the controllers, shots along the barrel, no camera recoil (T21-T23) | section 2, "ME2 (lane C ..." |
| ME2: the cinema screen and the interrupt prompt (T15) | "The game's start", "ME2 cinema (M5 ..." |
| ME2: the vault's distance, cue and comfort choices (T33) | section 4, "ME2's vault (lane E ..." |
| ME2: our menu, the omni-tool rail and gauntlet, the both-sticks hold (T37, T38, T43) | section 5, the three "ME2" lines |
| ME2: dark scenes and the picture defaults (T03) | section 6, "ME2's dark scenes" |
| ME2: the renderer's first headset run (T06) | section 7, "ME2 with Halcyon's renderer" |
| ME2 and ME3: everything the plans named that the checklist lacked (stereo fusion, floor lock, calibration, HUD legibility, sprint, squad, voice, galaxy, ME3's body, cinema, menus) | section 8, "The sequels, gathered from the plans (2026-11-16)" |

The LE3 plan's acceptance headset is a Quest 3 through Virtual Desktop; the null driver's roughly 31 fps says nothing
about stutter or pacing in a real headset.

## Open owner questions

Each is asked once. "Today" is what the build does if nobody answers; no default changes without a yes (rule 19).

**Open since 2026-12-24** (ME3's beta pass): **the game's radial blur** at explosions, which smears the whole view, hands included
(research/le3-mounted-guns.md section 17.4). Today: as the game has it, on every game. Recommended: off in VR like the motion blur
(`AllowRadialBlur False` among game/SystemSettings' built-in values; tried on ME3 only). **A fade to black while playing**
(research/69 item 21). Today: a black rectangle on the HUD panel with the world round it. Recommended: black over the whole view, as
the game means it. **ME3's planar floor reflections** (`[Performance] planarReflections`). Today: on; off on ME1 by the owner's word.

**Answered 2026-11-27** ("Let's move forward with your recommendations", after lanes BETA4 and BETA5; docs/knowledge/workstreams/sequels-beta.md): **the hitbox** (T31, research/23 section 10.8): build nothing for bullets once the per-game hit-rate A/B (10.8.5) confirms they hit the drawn body; if ME1's enemies turn out to aim at the pawn, answer ME1's aim with the drawn chest as ME2 and ME3 already do (option D); the pawn following real steps (B) and a dodge for swept boxes (A) not built. **ME3's double A on by default as on ME2** (T33, research/81 section 9.5): once a lane has added the climb-up request, ME2's step to the slot (`StepWalk`) and the cue on ME3, and a run has crossed the 18 vault and climb-up places of its first hours. **ME2's and ME3's hacking minigames** (B6): the sticks and A for the beta; after it, the fingertip on the wrist screen as left-stick input (option a). **The heavy weapon**: the game's own weapon wheel (the left trigger held, the left stick, A) for the beta, no body slot (superseded 2026-12-03, the owner: "both left and right hands to the back and both have to do a grip": the two-handed back grab, `[Holsters] heavyBackGrab`, docs/systems/weapons.md; the wheel stays as a fallback). **The next lanes**: ME2's remaining Lazarus blockers (LS65's squad Pull, LS85's First Aid) and its first hours, with the hitbox A/B; ME3's climb-up, step and cue. **After lane BETA7** (the owner, "For both of those decisions I agree with your recommendation"): ME3's double A vaults and climbs with the gun held, as ME2's (its grips let through; research/81 section 9.8.6 (a)); the controller guide names the double A on the sequels, in the flip's landing (T33).

**Answered 2026-11-28** (the owner, after lane BETA8: "Let's keep the double tap on"): ME3's double A stays on by default
although Mars' gondola is open (the cable car's script: the vault admitted with its cover switched on by hand, `MantleCover`
beginning nothing while the car isn't docked; research/81 section 9.9); the gondola with the car docked and Menae past the 500
gate are the headset check's (T33). ME1's enemies' aim point is not asked (nothing depends on it, research/23 10.8.5).

**Answered 2026-11-30** (T62; research/104 section 9): real hand collision. **Q1** "be like Half-Life: Alyx; ideally conform to the surface like a real hand": the drawn hand stays on the surface however far the controller goes and conforms (the palm turns flat, the fingers stop at and lie along it; research/104 section 5.1); **Q2** your own body is not in this work; **Q3** is Q1's, now; **Q5** Setup always builds the shapes. **Q4** (props the game gives no collision) waits for step 0.4's counts. Hands that hold a gun or a rung never turn.

**Asked 2026-11-21** (lane TRAV1, T57; research/81 section 3.2, offline): ladders and every whole-body move through one system.
**D1** how a ladder is climbed: (d) grip a rung or rail (a tick entering reach, a click on the grip), then a dip from black of about
half a second to the other end, the game's own climb running fast under the black so its triggers and end fire, the player
standing there as on foot (recommended as the default: your leaning, the most comfortable); (a) hand over hand, the game's climb
paced by the pull, a held hand staying on its rung (recommended as the option for players who want to climb); (b) a grab, then
the game's climb carries the body at its speed; (c) as today (the stick or A, the game's climb, a blink at the ends). One build,
a setting (`[Traversal] climb = dip | paced | ride | use`). **D1's details under (d)**: the end is the game's other node (never
ours); an interruption under the black fades in at once; combat allowed (or refused near an aware hostile); the gun put away by
the game's holster at the grab, drawn again by a holster grab. **D2** getting on (for (a), (b)): a grip on a rung, the game's own
walk-in and sprint-in answered "no" in VR (recommended); the double A; the game's walk-in as today. **D4** letting go mid-ladder
(for (a)): he hangs until a hand grips again (recommended); the game's own let-go (he falls going up); nothing. **D7** the hands
against the world: the shaped colliders the game knows (people, rungs, rails, a cover's top edge) first (recommended), traced
walls and crates later behind a key; people only. **D8** the vault: the double A stays and a two-handed brace on the cover top is
an extra commit (recommended); the brace only; the double A only. **D9** the legs on a ladder: tucked as through the vault
(recommended first); the feet on the rungs (later); hidden. **D10** ME1's mount and fall (A's tap, native): observed so the floor
lock and the base body hold through them, with a "Climb up"/"Drop down" cue (recommended); also a brace; nothing. **D11** ME3's
gap jump (A's first binding): observed as a move (recommended); refused in VR. **Answered 2026-11-21: "All recommendations"**;
built by lane TRV3 (2026-11-26, research/81 section 8). **Answered 2026-11-27:** a grip from the landing counts on the ladder's
head and on its rails 1.0 m above the landing ("Both").

**Answered 2026-11-21** ("All recommendations"): research/76 sections 6.1 and 6.2 (the base pose on, `exploreStance` retired
after the headset look, the acted-on table whole and by kind, flinches not knockdowns, the walking legs the game's until the
headset comparison, the stepping legs' drop and run steps kept, seats where he stands, the vault's landing bend accepted).

**Asked 2026-11-20, night** (lane AUD1, rule 33, T55; research/76 sections 2 and 6, offline): 28 places still show Shepard's
authored animation on the first-person body. One mechanism, the player's base pose, covers most of them, and five need a design
answer first. Assumptions the plan makes (say if not): (1) FPC8's scene hands are superseded: in every held moment the arms are
the controllers', and a hand gesture a scene needs is a scene action (T54); (2) a frozen pose (ours from ARDY, else one frame
learned from the game's idle) under the IK is the player's body, not an animation. **Q1** the legs while stick-walking: (a)
the game's locomotion cycle as the stick walk's legs, everything above the hips the base (recommended); (b) our own ARDY gait
by speed and direction; (c) standing legs sliding. **Q2** seats (today the view follows his authored sit-down): (a) a seat
is a place: one move down under a dip, a still seated lower body, the player's arms and head (recommended); (b) the view stays
the player's and the body stands beside the seat; (c) as today. **Q3** whole-body traversal (ME2's vault; ME3's roll,
ladders, climbs, heavy melee): (a) the base body through the move, the legs tucked, the view level, the game's root motion
and end notify, and ME3's roll refused in VR on foot like cover snapping (recommended); (b) the body hidden below the
shoulders during the move; (c) authored. **Q4** what others do to him (hugs, kisses, fights, a hand on the shoulder;
knockdowns, ragdoll, ME3's grabs): (a) such held scenes to the 3D screen by rule from the census kind, and on foot a
knockdown hides the body below the shoulders under a dip with a haptic (recommended); (b) the player's body with the other
actor's animation against it; (c) authored. **Q5** a scene action's B or timeout (lane ACT2): (a) the matinee played
through fast with the player's arms (recommended); (b) the rest on the 3D screen; (c) the authored drink, as today. **Q6** no
tracked controllers: (a) the base's arms at the sides (recommended); (b) the body hidden. Today: nothing is built.

**Asked 2026-11-20** (lane CEN1, the owner's idea "take the drink at Purgatory's bar ourselves"; research/74, the hands census,
offline): of 120,000 scripted scenes in the three games, 720 have Shepard's hands doing one of six gestures (drink 74, press 313,
take 168, give 20, salute 25, handshake 120; ME1 79, ME2 145, ME3 496), 89% of them conversation lines; 79 are level matinees,
28 of those started by a use (Purgatory's drink, Kasumi's bar on ME2's Normandy, Tali's picture in ME3's cabin, ME3's elevator
keypads). The proposal: pause the matinee at the gesture (`SeqAct_Interp.bPaused`, as walk-along does), give arm IK the arms,
detect the gesture, resume to the end (the game's effects unchanged); fights, kisses and anything done to him stay authored.
(a) Build it, and which kinds first? (b) Purgatory's drink as the prototype? (c) How strict a gesture (radius, hold, a timeout
after which the authored animation plays)? (d) Level scenes from uses first, conversation lines later? Recommendation: yes;
drink, then salute and handshake, then press, take and give last; Purgatory first (Kasumi's bar the alternative); lenient (a
clear motion within ~12 cm held 0.4 s, an 8 s timeout and B play the authored animation); level scenes first. Today: nothing
is built.

**Answered 2026-11-19:** "Should crouching behind a low wall count as cover even when your real eyes stay above it?" (lane SMOKE's
finding: the owner's natural crouch lowered his eyes to 1.52 m over walls about 1 m tall, 0 of 164 hits covered): "Yes I think so,
for seated players this should of course be necessary." **Built (lane CCV, T31):** while the game has Shepard crouched, VR cover
judges from his crouched head (his animated head bone), every game (research/23 section 7.8).

**Asked 2026-11-18, night** (lane SET, one settings file for the trilogy, T37; research/25 section 20.4): the first launch keeps,
for ME2, its own value where its file differed from ME1's: `[Hands] steadyIdle` (ME1 1, ME2 0), `[Sights] pistol` (none /
dot), `[Sights] reticle` (game / duplex), `[Voice] device` (the Oculus headset microphone / the default), `[Voice] model`
(small / tiny), `[WorldUi] wrist` (the same screens, another order), `[Cockpit] script` (cockpit-v2 / cockpit). Today: ME2 keeps
them (`[<section>.LE2]`) until a menu change shares one. Share all seven as ME1's at once, or leave each to a menu change?

**Answered 2026-11-18, night:** settings shared across the games ("I assume the settings for 2 would carry into me3", then "Yes,
share them"). **Built (lane SET):** T37's entry.

**Answered 2026-11-18, later** (the questions the audit lanes AU2-AU7 raised; the owner's words in quotes):

- **The shouldered gun on ME2 and ME3** (lane AU2's trace, docs/knowledge/audits/me2/weapons-and-sights.md): "Your
  recommendation": option B. No LT from the support grip; each shouldered shot's own calculations (accuracy, spread, ME3's
  sniper damage and shotgun cone) are made as zoomed for their duration only; the camera zoom, the scope sway and the
  melee/roll admission blocks never apply. ME2's sniper time dilation not included (option C). **Built (lane AU8, be1a47ba):**
  `game/ZoomedShots`; not the shotgun cone (a timer's ProcessEvent: research/le2-vrik.md "The shouldered gun on the sequels").
- **ME3's omni-blade with the gun put away:** "Option A": a fist stroke calls ME3's heavy melee action directly (the class's
  own heavy melee; biotic for Vanguards and Adepts), once a check shows it plays with no weapon equipped. **Built (lane AU8,
  2c549a7a):** it plays (research/le3-combat-fixtures.md "The omni-blade with the gun put away").
- **Shepard's body during a roll:** "Yes for now": hidden while the roll lasts. **Built (lane AU8, e4d35c24):** the body, head and
  gun in hand, `[Hands] rollHidesBody`.
- **ME2's render shape (question 18):** "Not sure, whichever leads to the better user experience": the lane measures both
  (cost, and every ME2 screen, the HUD, menus, the conversation wheel and the room screens at 4:3) and picks 4:3 only if
  nothing breaks, else keeps 16:9. **Lane AU9: 16:9 kept** (at 4:3 the power wheel at the hand showed the wrong part of the
  frame, for a 5% GPU saving; research/le3-flares-and-window.md section 6.1).
- **The sequels' eye distance** (26-34 units ahead of Shepard's head bone, ME1's about 4): "Need to validate in headset,
  whatever gets us closest to feeling like we are attached to the body." A headset A/B, prepared by a lane
  (notes/headset-checklist.md); today's value stands until then. **Lane AU9: built**: our menu's Advanced > Tracking > Eye
  position (headset test), Today / Between / At the face (`[Hands] eyeTest` 0/1/2, live): on the fake headset the eye 29, 18
  and 4 units ahead of Shepard's head bone on ME2, 29-32, 17-20 and about 3 on ME3 (research/38 "The sequels' eye distance,
  an A/B").
- **ME3's exploring start** (about 0.2 s to most of a run, ME1's 0.1 s): "Option A": the mod speeds it up, once the
  limiter is found (not `SFXModule_Locomotion`, which the player pawn lacks).
- **The VR hands tab's arm sample (`[Arms] armLengthM`):** "Your recommendation": it stays per game; the guided
  calibration's arm length is already shared.

**Answered 2026-11-18** (the questions of the ME2 and ME3 audits, docs/knowledge/audits/me2/summary.md and
me3/summary.md; the owner's words in quotes):

- **ME2's fifth reach zone, the SMG at the right thigh** (on by default): "Right thigh may work for now." Kept.
- **The sniper's magnification:** "sniper zoom is unified." One rule for the three games, read as ME1's (3.5x, then 7x
  after a flick, from a real zoomed render; rule 1). Today ME2 shows 8.0x and ME3 4.0x. **Lane AU2, 2026-11-18:** the levels
  are ME1's on both sequels (3.5x, 7x after a flick; game/Sights `ReadGameZoom`). **Lane AU3, 0601ef40:** the zoomed
  render is ME1's scope capture on both sequels (seen on ME2 at 3.5x and 7x; ME3 not yet).
- **ME3's default for conversations and cutscenes:** "Likely yes if it's default for the other two games." It is: ME1's 3D
  cinema screen is ME3's default, and ME3's menu (which offers Flat only and calls the screen "not available yet") is to
  offer it as ME1's and ME2's do.
- **ME3's render size:** "Follows headset like me1." The render target from the headset's eye size (ME1: 0.85 of it,
  FSR on), not a fixed 3072x2216; this replaces question 17 (c)'s answer of 2026-11-17. ME2's fixed 4096x2304 follows the
  same rule (rule 1; the ME2 audit's finding 12). **Built by lane AU4 (2026-11-18, T17):** the first VR start's rule on both
  sequels; ME2's target at least 16:9 (it draws no HUD on a near-square frame: question 18).
- **ME3, a gun let go is put away:** "Obviously yes, that should be default." `[Holsters] le3PutAway = 1` by default.
- **ME3's melee:** "Me3 melee will require letting go of the guns and doing a fist to summon the Omni blade for strikes."
  The hand holding a gun never strikes; an empty hand's fist brings out the omni-blade, and the strokes strike with it.
- **ME3, the left-hand push with a grenade equipped:** "Yes": it throws the grenade.
- **ME3, the omni-tool rail's Squad entry greyed until its figure is ported:** "That's fine for now."
- **Halcyon ME2's `VehicleHeadMode = 3`** (the head aims the Hammerhead's cannon): "vehicle head mode likely shouldn't be
  on. We'll be building out the models for first person default." Pinned to 1 by ME2's baseline (free look: the head turns
  the view, the stick aims; ME1's `makoHeadAim = 0`) until the Hammerhead gets the Mako's controls and a first-person
  cockpit. Upstream's own **`ConvoFirstPerson`** pinned off with it (one first-person conversation for the trilogy, ME1's).
- **ME3, a roll or hit reaction with snap turn on:** "I'm not sure, since I don't know how rolls should appear in VR," then
  "For roll we'll do your recommendation": a roll (and melee, a hit reaction, a cover entry) stays first person, the view
  level (never tumbling) and sliding with the body to where the move ends, the floor held, the snap turn still the
  player's, an optional vignette (as ME2's vault).
- **ME3's explore eye:** "Me3 eyes should match behavior from other games." Option (a) of research/38 "The sequels' constant
  eye": the renderer's standing rows (-35, 0, 65), the eye 35 units ahead of the hook bone as ME2's (lane AU6, dadb7461): forward
  34 units of Shepard's head bone exploring, 26 in combat (ME2 24-29), arm IK first person in a fight.
- **Earlier the same day** (the ME2 audit): no haptic cue at the chest on ME2 (no grenade slot there); one calibration for
  the trilogy unless a game's VRIK differs (built: T27); the shouldered gun's accuracy without the game's zoom (the proposal in
  docs/knowledge/audits/me2/weapons-and-sights.md, not built).

**Answered 2026-11-17** (lane REV's review of 57ae5b4e raised both):

- **B on the sequels** (ME2's B is `Console_Melee`: `TryExitCover 1 | TryMelee | LeaveWorld`; placement's hold and double tap
  also meleed): "B on ME2 and ME3 works as on ME1": squad placement (hold B, the arc; a double B regroups), never the game's
  melee on foot; melee is ME1's fist gesture. Built by lane MEL (T34): one melee path for the three games, B kept from the game
  on foot in VR on every game, ME1's fist and weapon strokes on ME2. ME3's melee stayed opt-in (question 7) until the
  owner's "All recommendations" later that day: **ME3's stroke melee is on by default since then** (lane DEF2, below); only
  its heavy "chamber and strike" waits for question 7.
- **ME3's sharpness, question 17** (the owner, 2026-11-17: "All recommendations"): (a) yes, mode 2 with the flare fix as ME3's
  defaults; (c) yes, 3072x2216; (b) the eyes' window only after a look at the HUD panel in a scene with a HUD (stays off).
  And **ME3's stroke melee on by default**, as on ME1 and ME2, the heavy one out of it. Built by lane DEF2: question 17's
  entry below, T09, T34.
- **The reload button on the sequels** (X is the hand power wheel there; the game's reload is X): "automatic reload for now".
  Checked by lane MEL on ME2's Save 4: the pistol fired dry reloads by itself (research/20 "The trilogy's one path"); nothing
  changed.

**Answered 2026-11-16 (evening)** (the owner's words in quotes; the questions below stay for the record):

- **2, faster shield recharge in VR cover:** "Faster recharge behind cover, yes." Lane GR builds it; how "in cover" is judged
  outside a shot is GR's reported choice.
- **4, ME2's first release:** "It should always be life sized stereo for all games." T09 is required for every game's
  release (lane LS); one-Draw (T08) is not required.
- **5, ME3's release bar:** "Release is in alpha, so we'll be doing more work to get feature parity." ME3 ships as an
  alpha on a subset like ME2, parity after.
- **6, sprint:** "Unified sprint." One sprint rule for all games (lane GR).
- **7, ME3's roll/evade input:** "I'm curious if the analog direction will allow vault and roll." Lane GR researches
  whether the stick's direction can tell a vault from a roll; nothing is built before the owner reads the design. The design
  (2026-11-16): research/le2-traversal.md "The stick's direction: vault or roll" (yes on ME3, which already reads the stick;
  ME2 has no roll; the owner's choice: whether a single A may still roll).
- **8, Thespian on the sequels:** "Thespian is experimental, same with first person." Offered as experimental on the
  sequels, as on ME1, and first-person conversations too.
- **10 (lane U3's), our quads under our menu:** keep them hidden on every game (today's behaviour).
- **The reload by hand (T26):** "putting my left hand to the hip makes no sense ... So don't enable that flow." Off by
  default on ME2 and ME3 (lane RL); the gesture is to be redesigned with the owner.
- **The second eye and dynamic shadows:** settings may differ per game ("I imagine we'd want to consider second-eye
  settings per game if they are all so different"), and "With our me1 second eye logic it breaks the dynamic shadows.
  So if we go down that path then we will need to disable dynamic shadows." Lane SP measures each option per game with
  and without dynamic shadows. **Answered 2026-11-17, the owner ("All recommendations"), built by lane DEF:** the second
  eye's defaults per game as lane SP2 measured them (ME2 `umbraShareResults = 1` and `sfrReplayRetry = 0`, ME3
  `umbraShareResults = 1`, ME1 unchanged: `plugin/RenderLeversTable.hpp`); dynamic shadows **on** on ME2 and ME3 (0.2-0.3 ms,
  each eye its own render) and off on ME1 (`engine::adapter::kVrDynamicShadows`; `vr-game-settings.ps1` and Setup write
  False for LE1 only; a player's `[SystemSettings] DynamicShadows` still wins). **Superseded the same night** by the
  owner's ME2 headset test ("disable the shadows entirely for both eyes": they differed between the eyes): dynamic and
  character shadows off on ME2 and ME3 (`kVrDynamicShadows` false for every game, `kVrCharacterShadowsOff`; 9f556c1a).
- **Earlier the same day:** the sequels' sights use ME1's systems for now; vaulting with a two-handed hold is allowed, with
  one hand to be considered ("The controls could get sloppy"; lane C4 compares); the trigger never draws a holstered
  weapon in any game; "Ideally I want everything consistent" (a per-game difference needs a reason the game forces).

**Asked by the plans and never answered**

1. **The picture defaults on ME2** (research/le2-picture.md section 5; the same question comes to ME3).
   - PS VR2 and other wired headsets: keep ME1's **neutral** (today), or a brighter profile for ME2's dark scenes?
   - Streamed Quests: keep ME1's **quest** profile (today; it puts 39% of a dark ME2 frame under the LCD's black floor),
     or an ME2 Quest preset without the mid-tone darkening and with a black lift (contrast 1.06, saturation 1.12,
     mid-tones 1.0, black +0.03; 11-12% under the floor)? The second needs a per-game preset, a new code path.
   - ME2's starting gamma: leave the game's `DisplayGamma` at 2.2 (today), or start it at 2.4-2.6 so the game itself
     lifts the shadows?
2. **Faster shield recovery in VR cover** (research/23-cover.md section 7). ME2 shortens the wait before shields recharge
   for a pawn in cover (multiplier 1.5). The VR cover rule answers only inside the damage call, so a VR player behind
   cover gets the damage cut but not the faster recharge (today). Grant it, or not? If granted, "in cover" isn't per shot
   any more: judged against the nearest hostile, or against every awake one?
3. **The vault's choices on ME2** (research/le2-traversal.md "What is left").
   - Whose facing counts: the pawn's, or the head's, by turning the pawn to the obstacle at the commit? **Today (since
     2026-11-18, lane CV2): the head's** (`[Traversal] facing = head`), because a barrier Freedom's Progress requires
     couldn't be crossed (research/le2-traversal.md "The vault Freedom's Progress requires"); `facing = pawn` the old rule.
   - With the weapon away: keep the refusal, draw on the double tap, or admit it holstered? **Today (since 2026-11-18):
     admitted holstered** (`[Traversal] holstered = 1`, nothing drawn); 0 the old refusal.
   - ~~The cue ("Vault" over the obstacle): off, or on by default once seen?~~ and ~~The window the game asks for (within
     0.39 m, facing within 45 degrees): keep it, or widen it?~~ **Answered "C" (both), the owner, 2026-11-19:** the cue on by
     default (`[Traversal] cue = 1`), and a double A within 1.5 m, the head within 60 degrees, steps Shepard to the slot with
     the game's own walk and vaults (`stepTo`, `stepReachM`, `stepFacingDeg`; lane RLD, research/le2-traversal.md "The step to
     the vault").
   - The comfort mask during the move: none (today), the vignette, or a blink? And the view: the game's (today) or held
     level?
   - Both hands on the gun through the vault (today, measured: the hands stay on their controllers and the gun) or the support
     grip let go for it (measured sloppy: arm IK falls to third person for 0.7 s while the game leaves its zoom camera)?

**Raised by putting the plans side by side**

4. **What ME2's first release must have beyond M1-M5.** M1-M5 include neither life-size stereo (ME1's default; the older
   ME2 and ME3 plans both made "metric stereo" a gate) nor one-Draw stereo (for ME1's 0.1.0 the owner judged two full
   renders too slow to ship, 2026-11-06). Ship ME2 on Halcyon's two-render, 50-units-per-metre stereo (today's plan), or add T09, or T08, or
   both to the first release? T09's measurement and T07's probe give the numbers to decide with.
5. **ME3's release bar.** ME2 ships on a first-release subset with the rest after. The LE3 plan asks for every
   applicable package and a campaign and DLC matrix before any release. Does ME3 ship on ME2's bar (body, aim, holsters,
   reload, menus, cinema, interrupts) or on the full matrix?
6. **Sprint on the sequels.** ME2 keeps its native Storm "by design"; ME3 runs ME1's VR sprint module with a native
   admission. One rule for both, or is there an ME2 fact that forces the difference?
7. **ME3's heavy melee.** Proposed and staged: arm deliberately, then strike ("chamber and strike"), never "swing
   faster". Approve that, or another input? And which input rolls and evades, given A is use and the double A vaults?
   (ME3's light stroke melee is on by default since 2026-11-17, lane DEF2; this question is only the heavy one, which stays
   opt-in: `mevr melee heavy-gestures on`.)
8. **Thespian mode on the sequels while Shepard still speaks.** Neither sequel can mute or skip Shepard's recording yet,
   so a line the player read aloud is said again. Offer the mode that way (experimental, as on ME1), or keep its row
   greyed until the skip works?
9. **Squad weapons' style on the sequels.** ME1's default is the game's own weapon wheel at the hand; both sequels run
   only our drawn menu. Is the drawn menu the sequels' style for good, or is the game's wheel at the hand still wanted?
   **Answered 2026-11-18, the owner (in the headset on ME2): the game's wheel.** "I think we should just remove the custom
   menu and just always default to the classic menu to change their weapons." Built (T45): the drawn menu is removed on all
   three games.
10. **Our own quads under our menu** (put to the owner by the coordinator, 2026-11-16; research/trilogy-seams.md "ME3 as
    ME1"). On every game our menu (and the running calibration) is the only quad of ours while it is drawn; the world stays
    under it. Keep the HUD panel, the ring and the wheels visible under it too? **Answered 2026-11-16, the owner: no; they
    stay hidden under our menu on all three games (today's behaviour).** Nothing to build.
11. **The SMG's slot on the sequels** (T25; lane SG, 2026-11-17, research/le2-vrik.md "The SMG at the small of the back").
    Both are built: the front of the right thigh (`[Holsters] smgSlot = thighRight`, today) and the small of the back
    (`lowerBack`, the owner's ask). Which is the default? What the games themselves do: they hang the SMG at the pistol's
    holster on the left side of the waist (only one of the two is shown when both are carried) and the shotgun at the lower
    back. The lower back is out of an inside-out headset's view (a lost controller's place is kept 0.75 s there) and a hand
    reaching it passes the pistol's right hip; the thigh is in view and clear of the pistol.
12. **ME3's lens flares with each eye's own frustum** (T09; lane FXR, 2026-11-17, research/30 9.4 item 6). With a PS VR2's
    eyes replayed, every lamp's flare in ME3 sits off its lamp, at the same pixel of both eye images (which look different
    ways), so it can't fuse: the sprite is placed through the CPU's symmetric window while the image is the eye's own
    off-centre frustum (mode 2). The fake headset's symmetric eyes hid it; ME2's lamps showed none; ME1 has the same
    mechanism for the sun's sprite near the edges. Options: keep mode 2 and find where ME3 places the flare (Ghidra) to give
    it the eye's matrix; or run ME3 in mode 1 (the eyes' union window, flares right, about 15% fewer pixels per degree on a
    PS VR2) until then. Recommended: mode 1 on ME3 for its first headset test, the flare path as a lane. **Answered
    2026-11-17, the owner ("All recommendations"): mode 1 on ME3** (lane DEF: `MELE3VR.ini [VR] MetricEyeFrustum`, LE1's
    `sfr2MetricEyeFrustum`, 0 by default and not pinned by the baseline; ME1 and ME2 keep mode 2). The flare path stays a
    lane for later. **Found and fixed by lane FL (2026-11-17), off by default:** the way back to mode 2 is question 17,
    answered the same day: ME3 renders mode 2 with the fix by default since lane DEF2.
13. **ME3's heavy weapon and the holsters** (T25; lane FX2, 2026-11-17). A heavy weapon has no body slot, so the holsters
    see an empty hand: a right-grip squeeze inside any slot (the right shoulder's, close to where a heavy weapon is held)
    calls `SwitchWeapon`, and ME3's own `SwitchWeapon` puts the heavy weapon down with `SFXHeavyWeapon.PutDownWeapon`, which
    in single player throws it away (`bTossOnWeaponSwitch`) for good. ME1 has no heavy weapon, so there is no ME1 rule to
    follow. Today: the grab switches (and drops it). The options: (a) while a heavy weapon is out on ME3, a grab at a slot is
    refused with the refusal buzz and a log line, and only the game's weapon wheel switches away; (b) the same, but a second
    squeeze within a second switches (a deliberate double grab); (c) keep today's. ME2's heavy weapon stays in its inventory
    on a switch, so ME2 needs none of this. **Answered 2026-11-17, the owner ("All recommendations"): (a).** Built (lane
    CTL): while ME3's `SFXHeavyWeapon` is in hand a grab at a slot is refused with the refusal buzz and a log line
    (`body_slots::Action::SwitchRefused`; `mevr weapon` refuses too); ME2 keeps its draw (its `SwitchWeapon` keeps the
    heavy weapon: no loss). Unit-tested; the game check waits for an ME3 combat fixture (research/le3-combat-fixtures.md).
14. **The raw right stick click on the sequels** (lane FX2, 2026-11-17). The click still reaches the game as R3 (Halcyon's
    double-click recenter reads it; ME1's R3 does nothing in VR). ME2's R3 is `Console_ShowMap` (a tap opens the area map,
    a hold turns the objective radar on); ME3's R3 is `Console_NavAssistanceOrCoverTurn` (every press: a cover turn, a point
    of interest, else `ShowAreaMap`). So the power wheel's hold also brings up the radar on ME2 and, on ME3, may open the
    area map before the wheel. Keep the R3 (today), or keep R3 from the game on foot while the click's hold is the power
    wheel's (ME1's effect: R3 does nothing there), leaving the area map on the omni-tool's Map entry? **Answered 2026-11-17,
    the owner ("All recommendations"): keep it from the game.** Built (lane CTL): on the sequels a press of the click that
    begins while the mod owns it (`kFlagModPowerHold`: on foot and in the wheels) never reaches the game as R3
    (`gamepad::Options::keepPowerClick`, set by the sequels' bridge); other modes keep the click. ME1 unchanged: its R3 is
    `ChangeMagnification` (a zoomed scope's step, no screen) and Halcyon LE1's double-click recenter reads R3 from the
    game's pad (the sequels' recenter is a double Back). The map: the omni-tool's Map entry on both sequels. Seen on the
    fake headset: ME2 Save 4 (a tap and a hold call no `ShowAreaMap` or objective radar any more; the Map entry opens the
    `AreaMap` page) and ME3 Save 31 (no point of interest or area map; the Map entry opens the deck map).
15. **A refused holster draw on ME1** (lane FX2, 2026-11-17). On the sequels a grab where the game allows no combat (a hub,
    the Normandy) is refused with the refusal buzz. On ME1 the grab buzzes as a draw and nothing comes out
    (`SFXGameModeDefault.SwitchToWeapon` refuses by itself; a warning 3 s later). Give ME1 the sequels' refusal too (one
    rule), or keep ME1 as it is? **Answered 2026-11-17, the owner ("All recommendations"): one rule.** Built (lane CTL): the
    shared draw asks `BioPlayerInput.IsCombatEnabled` first on every game (what ME1's `SwitchToWeapon` asks), and a refusal
    is the refusal buzz and `the <gun> stays in its holster: the game allows no combat here`. A haptic and log change on
    ME1; checked at the same pose (identical but for the combat-off grab: research/le2-vrik.md).
16. **ME2's "leave" on B** (T34; lane MEL, 2026-11-17). With B kept from the game on foot, its other two uses there are gone:
    `TryExitCover` (nothing: no cover snapping in VR) and `SFXGameModeBase.LeaveWorld`, which outside combat fires the level's
    own `SFXSeqEvt_LeaveWorld` events (its script, read 2026-11-17: the levels that let the player leave by the button). ME1's B
    had no such use. Today: nothing reaches it on foot. Options: (a) an entry on our menu's top bar or the omni-tool's rail
    that calls `LeaveWorld` on the game thread (as Game menu and Holster do); (b) B tapped (not held, not double) reaches the
    game only where a level has a leave event; (c) leave it. Which levels carry the event is a scan away
    (`tools/conversation-scan --script grep:` over the levels). **Answered 2026-11-17, the owner: (a), a Leave entry on the top
    bar next to Game menu and Holster.** Built (lane LV, research/28 "Leave"): it closes our menu and the mod calls `LeaveWorld`
    on the active mode on the game thread two ticks after the menu's pause is lifted; it shows only where that would act (on
    foot, out of combat as the game's own `InCombat` says, an armed `SFXSeqEvt_LeaveWorld` loaded: enabled, not used up, not
    behind a closed gate), told to the host each tick by HostServices v44 `setGameMenuOffers`. ME3 binds the same leave on its B
    tap (`Console_Melee`: `OnTap 0.3 TryMelee | LeaveWorld | ...`), so ME3 has the entry by the same rule; never on ME1 (its
    only `LeaveWorld` is the Mako's X). The levels: ME2's assignments after their end (one shared prefab: "return to the
    Normandy?"), the post-credits cabin scenes, the shooting gallery; ME3's Citadel party, dance floors, casino race and combat
    simulator.
17. **ME3's sharpness: mode 2 with the flare fix, the eyes' window, a taller render** (T09; lane FL, 2026-11-17,
    research/le3-flares-and-window.md sections 3 and 4). All three are built and off by default; each eye's pixels per
    degree (across x down) with the PS VR2's eyes, same life-size stereo in all:
    - (a) **Mode 2 back on ME3 with the flare fix** (`MELE3VR.ini [VR] MetricEyeFrustum = 1`, `ASI\LE3MEVR.ini [Stereo]
      flareWindow = 1`): 14.6 x 7.3 today -> 19.2 x 11.3; every lamp's flare on its lamp in both eyes; no measurable cost.
      ME3 then runs ME1's and ME2's mode. Recommended.
    - (b) **The eyes' window on ME2 and ME3** (`[Stereo] windowEyes = 1`): the fill window today takes upstream's
      side-by-side half-eye aspect and is 56% taller than the eyes; the union gives mode 1 11.3 down instead of 7.3 at no
      pixel cost, and mode 2 a culling window no taller than the eyes. Recommended, after a look at the HUD panel in a
      scene with a HUD (Save 31 draws none).
    - (c) **A taller render for ME3** (`RenderW`/`RenderH`, multiples of 8): 3072x2216 gives 14.6 down in mode 1, 19.2 x 14.6
      in mode 2, for 28% more pixels (about +0.6 ms GPU on the 4090 at Save 31; the render thread, draw-bound, unchanged
      within the noise). The PS VR2 asks for about 17.7 x 18.9. Optional; the menu's sizes are all 16:9 today.
    - Not recommended: mode 1 widened to mode 2's sharpness (4056x1728): the same picture as (a) for 32% more pixels.
    **Answered 2026-11-17, the owner ("All recommendations"): (a) yes, (c) yes, (b) after a HUD check.** Built by lane DEF2:
    ME3's defaults are now `MELE3VR.ini [VR] MetricEyeFrustum = 1` (le3 `me2_menu.cpp` `LoadValues`' default) with `[Stereo]
    flareWindow = 1` (`plugin/FlareWindow`'s default when the key is missing) and a 3072x2216 render (the code default of
    `RenderW`/`RenderH` in le3 `d3d_capture.cpp` `ArmResolutionSpoof`; `src/halcyon/le3/runtime/MELE3VR.ini`, which
    `tools/deploy-asi.ps1 -Game LE3` and MEVR Setup install when there is none; `vr-game-settings.ps1 -Game LE3`'s ResX/ResY;
    the runner's preview). `[Stereo] windowEyes` stays 0 on both sequels until the HUD panel is seen in a scene with a HUD.
    Seen on the fake headset with the PS VR2's eyes replayed (Save 31, run `def2-lane\runs\LE3-20261117-144209`): mode 2, each
    eye 19.2 x 14.6 px/deg from a 3072x2216 target, the lamps' flares on their lamps in both eyes (a canary with `flareWindow
    = 0` put them off again), life-size as before (research/le3-flares-and-window.md section 5).
18. **ME2's render shape** (T17; lane AU4, 2026-11-18, research/le3-flares-and-window.md section 6). ME2 renders any size
    whose sides are multiples of 8, but draws no HUD on a near-square frame (0.85 of a PS VR2 eye is 2400x2448): at 4:3 and
    16:9 the HUD is whole. The first VR start now widens ME2's target to at least **16:9** (every ME2 screen has been seen at
    that shape; on a PS VR2 4352x2448, 13% more pixels than today's 4096x2304; a Quest 3 over Link 3344x1880). **4:3** would
    be 3264x2448 / 2504x1880, 25% fewer pixels than 16:9; only the HUD was checked at it. Recommendation: 4:3 after a look
    at ME2's menus, conversation wheel and room screens at that shape; 16:9 until then. **Answered 2026-11-18 ("whichever
    leads to the better user experience"), measured by lane AU9: 16:9** (4:3 broke the power wheel at the hand and saved
    about 5% of the GPU; research/le3-flares-and-window.md section 6.1).
19. **Backing up with the weapon away** (T21; lane M2W, 2026-11-18, research/29 "Backing up on the sequels"; the owner: "my
    avatar does a side strafe instead of walking backward"). Exploring, ME1 and ME2 turn Shepard to run where the stick points
    and have no backward run; the legs keep the run with the spine at its 60 degrees, so backing up the legs run 120 degrees
    off the motion. With a weapon drawn both backpedal, legs right. Options: (1) keep it; (2) `[Hands] legsTwistDeg` 90 (90
    degrees off, the spine wrung); (3) backpedal exploring with the explore run played backwards (needs the AnimTree read:
    `posture-walk.ps1 -Phases tree`); (4) backpedal with the combat branch's directional legs. Recommendation: (3) if the run's
    sync group takes a negative rate, else (4); (1) until the tree is read. Today: (1).
20. **The physical crouch's margin and a lean** (T31; lane M2W, 2026-11-18, research/23 section 8.1; the owner: "When my hand
    touches an NPC or companion, I go into a kind of crouch"). The calibration's threshold is half way down to the measured
    crouch, capped at 0.92 of standing: with the owner's shallow calibrated crouch (31 cm) a 15 cm drop crouches, and his reach
    (eyes 1.69 m of 1.86 m) did. Built, off: `[Hands] crouchMinDropM` (the crouch at least that far under standing, never below
    the calibrated crouch; 0.25: the crouch at 1.61 m) and `[Hands] crouchLeanRatio` (a drop that took the head that many times
    as far forward is a lean; 1.0). Recommendation: both (0.25 and 1.0) on every game. **Answered 2026-11-18, the owner: "Yes,
    please turn on those fixes so I can validate them in game": both on by default, every game.**
21. **The sequels' frame wait off a streamed Meta headset, and the per-game performance defaults** (T10, T08, T17; lane
    BETA11, 2026-11-28, [research/94](../research/94-sequel-performance-pass.md) section 9). Both sequels wait for the runtime
    late for every headset; ME1 waits early except on a streamed Meta headset. Measured on SteamVR's null driver (30 fps, the
    GPU at P3): the early wait halves the render thread at every heavy place (ME2 Lazarus 9.8 -> 5.2 ms, ME3 Earth 31.6 ->
    7.3), frames over 11.1 ms 25-100% -> 0-1%, no lever changes the picture. (a) ME1's auto on the sequels: early for a
    headset that isn't a streamed Meta one (the PS VR2, an Index, a Pimax), the late wait kept for the Quest over Link or Steam
    Link until the owner's Quest run (one line, `plugin/HalcyonSequelBridge.cpp` `EarlyFrameWait(false)` -> `(true)`);
    (b) today: the late wait for every headset; (c) the early wait for every headset (no: ME1's Quest dropped to half rate
    after a load with it, 2026-11-07). **Recommendation: (a)**, then the Quest's own A/B (notes/headset-checklist.md section 8,
    "B4"). The other levers keep their defaults (research/94's table: `umbraShareResults`, `sfrReplayRetry`, dynamic shadows,
    ambient occlusion, grass 0.5, Balanced's size); ME2's Performance row has an FSR that never runs (its 16:9 is wider than
    any eye): whether the row says so is the owner's wording. **Answered 2026-11-28, the owner:** "For the CPU threading, I
    assume we would default to me1's rule" and "Everything else I think your assumptions": (a), built (T10); the other levers
    as shipped. The owner's goal for what is left: "get the sequels to feel as much like me1 for most/all interactions."

**Defaults waiting for a seen result and a yes** (not questions yet): `[SquadOrders] place` on the sequels (ME1's is on),
`[Traversal] cue`, ME3's heavy melee and traversal gestures (its stroke melee is on by default since 2026-11-17), the
galaxy projector replacing
the flat presentation, `exploreStance` and `steadyIdle` on ME1.

## Where the old plans' items went

Every package, milestone and remaining-work item of the old plans, and the entry that carries it now.

| old item | here |
|---|---|
| continuation plan M1 (engine access) | T04; M1.6 the scripted save load: T05 |
| M2 (host services), its "What is left of M2" | T01, T02; the floor lock's correction and manual height: T21; the unserved services: T45, T40, T44, T47 |
| M3.1-M3.3 (hand aim, body, the gun) | T22, T23, T21, T24 |
| M3.4, M3.5 (holsters, reload) | T25, T26 |
| M4 (menu, calibration, omni-tool) | T37, T27, T38, T39 |
| M5 (cinema screen, interrupts) | T15 |
| M6 table: comfort; wrist and gun HUD; labels; cover, crouch, sprint; powers; roster and placement; weapons, orders, voice; Thespian and world conversations; galaxy | T30; T41; T40; T31, T32; T44; T46; T45, T46, T47; T48, T49; T42 |
| M6 guide packages A, B, C, D, E, F, G | T40, T45, T46, T47, T48, T49, T42 |
| M7.1, M7.2, M7.3 | T04, T52, [Headset-only checks](#headset-only-checks) |
| le2-port-implementation-plan P0, P1, P2 | T01, T04, T06 |
| P3, P4, P5, P6 | T21-T24; T26; T30-T33; T25, T44-T47, T34 |
| P7, P8, P9 | T15, T39, T48; T42, T35; T05, T52 |
| its "Minimal ME2 proof" table | the "Closes when" lines of T06, T21, T22, T26, T31, T33, T44, T08 |
| le2-port-reuse-map: pinned sources, the Overlord candidates | rule 28; T26 |
| le2-from-le1 3.1 "carry these ME1 fixes in" | T09, T01 (R34), T53, T02 (R17), T11, T08, T03, T13 |
| le2-from-le1 3.2, 3.3, 3.5 | T04; T05; T05 |
| le2-from-le1 3.6, 3.7, 3.8 | the feature entries; T15; T42, T35 |
| LE3 plan L3-0, L3-1, L3-2 | T05, T04, T01/T02/T06 |
| L3-3, L3-4 | T21, T22; T37-T41, T15, T48 |
| L3-5, L3-6 | T24, T25, T26; T44-T47 |
| L3-7, L3-8, L3-9, L3-10 | T34; T30-T33; T42; T52, T04, T51 |
| its "Specific adapter work" paragraphs | the "Left, ME3" lines of T26, T44, T34, T33, T48, T42 |
| le3-port-reuse-audit's table | each row's feature; "Holsters": T25; "Scripted actors and campaign": T35, T52 |
| me3-overall-goal-handoff "Remaining work" 1-8 | lanes; T42; T05; T22-T26, T44-T46, T34; T39-T41, T33; the "Closes when" lines; T07, T10; T52 |
| its section 4 (mirror cadence, performance) | T07 |
| galaxy-projector-handoff "Remaining work" 1-5 | T42 (1-4 ME3, 5 ME2), T16 |
| trilogy-design's mechanics table | rules 4-11, 13, 14, 18; its change log stays the record of mechanic changes |
| ROADMAP "Where each game stands", the per-game sections | [Shipping](#shipping-per-game) |
| ledger "Found while auditing" | T11 (shadows), T03 (tonemap), T14 and T41 (latent LE1 names), T47 (llama gating), T13 (`RecenterTiltDeg`), T44 (`mappedPower` in ME2 snapshots: GF) |

Every ledger row: R01 T06 · R02-R05 T08 · R06 T09 · R07-R09 T08 · R10 T12 · R11, R12 T11 · R13-R16 T03 · R17 T02 · R18,
R19 T14 · R20 T02 · R21 T15 · R22 T18 · R23 T09 · R24 T10 · R25 closed · R26 T07 · R27 T06 · R28 T13 · R29 T19 · R30 T20 ·
R31 T16 · R32-R34 T01 · R35 T17 · G01 T21 · G02 T22 · G03 T21 · G04, G05 T22 · G06, G07 T24 · G08 T25 · G09-G11 T23 · G12
T28 · G13-G15 T21 · G16 T27 · G17 T30 · G18 T29 · G19-G21 T37 · G22 T38 · G23, G24 T39 · G25 T42 · G26 T39 · G27 T40 · G28
T41 · G29 T44 · G30 T45 · G31, G32 T46 · G33 T47 · G34 T46 · G35 T48 · G36 T49 · G37, G38 T50 · G39, G40 T31 · G41 T26 ·
G42 closed · G43 T34 · G44 T35 · G45 T36 · G46 T51 · G47 T52 · G48 T53 · G49 T43 · G50 T04 · G51 closed · G52 T04 · G53
T01 · G54 T05 · G55 T04 · G56 closed · G57 T45 · G58 T32. Forks 1, 2, 13 T02 · 3 T42 · 4 T33 · 5 T45 · 6 T44 · 7, 8 T03 ·
9 T16 · 10 T05 · 11 T30 · 12 T34 · 14 T01 · 15 stays per renderer.

## Where the old plans disagreed

Each with both sides and the side this page takes.

| # | one side | the other | taken here |
|---|---|---|---|
| 1 | The galaxy map on a flat panel or table first, the hologram "a later milestone" (le2-port-implementation-plan "Product decisions"; le2-from-le1 3.8; continuation plan M6's `nativeTable`) | "A smaller floating flat screen ... does not satisfy this requirement"; "ME2's unfinished presentation cannot stand in" (galaxy-projector-handoff; LE3 plan "Galaxy") | the later one: the owner's correction of 2026-11-15 (rule 14) |
| 2 | "Stable stereo and metric scale" is P2's completion evidence, and "metric stereo in both eyes" is L3-2's gate; le2-from-le1 says to carry life-size stereo in at import | the continuation plan's M2 never lists it, and both sequels run upstream's 50 units per metre | open: T09, [question 4](#open-owner-questions) |
| 3 | The owner wants native HDR and "the default goes back once HDR works" (answer 5); the ME3 handoff still lists "native HDR opt-in" as unaccepted work | "We can take the HDR lane out of play" (answer 6, later the same day) | the later one (rule 12); the HDR work is dropped |
| 4 | "Computer use is a fallback, not the scenario driver" (le2-port-implementation-plan); "computer use is only a fallback for launch" (galaxy-projector-handoff, 2026-11-15) | "Runs are driven by script only, no computer use" (the owner, 2026-11-14) | the owner's (rule 22): a launch that fails is fixed in the launch script |
| 5 | `tools/qa-le2` "is the LE2 runner; don't port `fake-headset-session.ps1` to it"; its protected runner "becomes the ME2 test runner" (le2-from-le1 3.3; continuation plan "Who and when") | `tools/le2-halcyon-run` is the runner every lane uses, and "extend existing runners ... rather than introducing another launcher" (LE3 plan rule 6); the ledger counts three launchers | one runner with `-Game` (T05), grown from `le2-halcyon-run` |
| 6 | One lock agreed between `game-slot\lock.json` and `qa-cafeteria.lock` (le2-from-le1 3.3 step 3) | a third lock, `tools/le2-halcyon-run/run-lock.ps1`, is the one all lanes use | `run-lock.ps1` (rule 23); the other two fold into it under T05 |
| 7 | ME2 ships after M5 with the rest after (the owner, answer 4) | P9 and L3-10 ask for the campaign and DLC matrix and all packages before a release | ME2: the owner's. ME3: [question 5](#open-owner-questions) |
| 8 | ME2's sprint is the game's native Storm "by design" (continuation plan M6) | P5 and le2-from-le1 3.6 list `game/Sprint` for porting, and ME3 runs it (L3-8) | "Unified sprint" (the owner, 2026-11-16): one `game/Sprint` for the three (lane GR) |
| 9 | The Hammerhead's "physical cockpit is a later explicit gate", and "do not reuse Mako physics writes or weapon assumptions" (le2-port-implementation-plan P8; reuse map) | "ME1's Mako controls and cockpit, for now" (the owner, answer 3) | the owner's, with the reuse map's limit kept: the control geometry and panel code, not the physics writes (rule 13) |
| 10 | "Use physical cover with equivalent native combat benefits" (le2-port-implementation-plan "Product decisions") | the VR cover rule gives the damage cut only; the faster shield recharge is "open, the owner's choice" (research/23) | "Faster recharge behind cover, yes" (the owner, 2026-11-16): built, research/23 section 7.5 |
| 11 | Interrupts "pop up beside the matching hand" (trilogy-design's table) | the prompt shows on the cinema screen's UI layer, taken by the triggers (continuation plan M5.2) | the later one (rule 11) |
| 12 | Vehicles and the galaxy "on a cinema screen / panel to start"; "physical heat-sink reload everywhere", ME1 included; one holster layout with the SMG at the left hip (trilogy-design) | ME1 shipped a cockpit, a projector hologram, the vent instead of a reload, and the shotgun at the left hip | what ME1 shipped is the reference (rule 1); trilogy-design is historical |
| 13 | "Do not enable the current non-LE2 Thespian branch: it contains LE1 assumptions" (LE3 plan "Cinema and dialogue") | the ME3 handoff and the ledger record ME3's own Thespian adapter reading three native wheels | the later one: the adapter replaced that branch |
| 14 | "M6 follows the first ME2 release", and that release has M3, which includes holsters (M3.4) and the reload (M3.5) (continuation plan M6, M7) | on 2026-11-15 the owner authorized M6's parity work in parallel and its packages A-G were built; holsters are still missing and the reload is linked into nothing (ledger G08, G41) | both stand: M6's code is on main, and T25 is still owed to ME2's first release; T26 is off since the owner's decision of 2026-11-16 (later, its gesture to be redesigned) |
| 15 | Squad placement is on by default (ME1) | opt-in on both sequels | settled 2026-11-17: on by default on ME2 once seen working on Save 4 (T46; ME3's code default was already on) |

## Dropped, with reasons

Items in the old plans that this page deliberately doesn't carry.

- **Native HDR on ME2 and ME3** (research/le2-hdr.md steps 1-6; the ME3 handoff's "native HDR opt-in and headset
  appearance"). The owner took HDR out of play on 2026-11-14. T03 keeps the tonemap only because it comes free with the
  one pipeline.
- **The classic menu's VR hands tab and menu pointer on the sequels** (G56). Our main menu replaced it; the sequels'
  developer fallback is upstream's own menu.
- **trilogy-design's `games/` directory layout, the MassFPS first-person base and `SDK_TARGET_LEn` branching through
  LExSDKv2.** The code is in `src/core`, `game`, `plugin`, `engine` and `ue3`; first person is Halcyon's; LExSDKv2 is
  being removed.
- **The P0-P9, wave A/B/C and "at most three workers" dispatch, named `work/le2-*` branches and per-package handoff
  form** (le2-port-implementation-plan, le2-from-le1 section 4). Lanes, this page's entries and the ledger replace them.
  The evidence the handoff form asked for is rule 27.
- **Pad pulses and their focus logging** (le2-from-le1 3.4). Replays with `-Inputs` and `GuiKey` events replaced pulses,
  and the diagnostic host that sent them is to be retired (T05).
- **Moving the diagnostic observers onto `ue3` handles one by one** (continuation plan M1.5; le2-from-le1 3.2 step 5).
  The Halcyon host's modules are moved instead (T04); the observers go with the diagnostic host.
- **The stale status headers in four ME2 research notes** (le2-from-le1 3.9). Those notes are records now; their later
  dated sections stand.
- **The Titanfall VR source question** (le2-port-reuse-map). Settled: closed, never used (rule 28).
- **The 60% and 5/9 completion figures** (galaxy handoff; M6 guide). Their authors withdrew them as measures; the
  ledger's totals are the count.
- **ROADMAP's "Later" ideas** (walking around the room, the game's own scope reticles) and the release checklist's
  remaining ME1 decisions. ME1 product work, not trilogy parity: they stay where they are.
- **A VR treatment of ME2's hack and bypass minigames beyond the game's own screen on the wrist.** No plan designed one;
  T39 carries "the native screen, usable" and nothing more until the owner asks.
