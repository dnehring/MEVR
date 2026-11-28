<!-- SPDX-License-Identifier: MIT -->
# 95. ME3's action cameras in first person, the game's pause without focus on the sequels, Thespian's skip on the sequels (2026-11-28)

Lane BETA13, three of the beta's non-blocking unification gaps ([the beta workstream](../docs/knowledge/workstreams/sequels-beta.md)
"Unification gaps"; docs/trilogy-plan.md T34, T36, T48; ledger rows G43, G45, G35). Everything here was measured on this machine by
script on the fake headset (the skill `sequel-run`); session folders are under `%LOCALAPPDATA%\MEVR\sessions\` (never in the
repository). Scratch scripts of the runs: the session folders' `t34-*`, `t36-focus-*`, `t48-*` subfolders hold their console
transcripts.

## 1. ME3's action cameras (T34)

### 1.1 Before: what each camera does

Stretch `20261128-124254-828-LE3-beta13-me3` (Save 31, then `me3-combat.ps1`: Firebase Dagger, the Avenger drawn, god on); the
mod's `camera: mode` lines (game/CameraProbe's `TickLe1`, on ME3 since lane AU5) give each mode's hook and offsets, and
`mevr camera trace` the game camera against the pawn every mod tick (about 30 a second on the fake headset), judged by a scratch
script (the camera's place in the pawn's axes; a row counts as "out" when it stands more than 60 units from where the trace
began). Every one of them hooks the `Camera` bone, as Combat does:

| camera | how it was made | HookOffset | Offset | the game camera from the pawn | out of first person |
|---|---|---|---|---|---|
| Combat (the reference) | standing, rifle drawn | (-30, 20, 90) | (-65, 20, 35): the constant eye | 35 ahead, 55 up | - |
| `SFXCameraMode_Melee` | a replayed open left hand stroke, the rifle in the right (`TryMelee`, `SFXCustomAction_RifleMeleeOne` 75 at a trooper), three strokes | (-30, 0, 80) | (80, -44, 15) | **110 behind, 44 aside, 65 up** | 0.5-0.6 s each (Interpolate in 0.29 s, Melee 0.29 s, Interpolate out 0.25 s) |
| `SFXCameraMode_HitReaction` | a knockback (`mevr knockdown start 95`, `SFXCustomAction_KnockbackImpactRight`; seen once by itself at the fixture's start) and a blow taken (91, `MeleedRight`) | (-30, 0, 80) | (120, -44, 15) | **150 behind, 44 aside**, 65-80 up | 1.2 s (95), 2.2 s (91) |
| `SFXCameraMode_Roll` | a replayed forward A | - | - | - | **none: no roll in VR** (`traversal LE3: refused the game's TryRoll from PressAction`, research/76 10.3) |
| `SFXCameraMode_EnterCover` | the snapping allowed (`mevr cover snap on`), Shepard walked 0.5 m from the nearest `CoverLink` actor (Firebase Dagger's `CoverLink_20`), A | - | - | - | **not reached**: `TryAcquireCover(wide, test only)` found no slot there (a link actor's place isn't its slots'); VR refuses the snapping by default anyway |

- **The eye's height** was already the player's through all of them (lane AU2's `vr::IsActionCamera` in the floor lock): `floor
  lock: ... final eye 1.7526 m` before, during and after each melee (the correction 31.1-32.3 units: the camera's 10-unit rise
  taken out). What left first person was the horizontal place: 145-190 units behind the eyes for half a second to two seconds.
- **The hit flinch** (`PlayerStandardImpact` 81, `...Forward` 83, the troopers' fire) never makes a camera of its own: those are
  refused in VR anyway (research/92). The HitReaction camera comes with the knockdowns, whose body research/76 10.2 already hides
  under a dip; the view stood third person behind the hidden body for the rest of the knockback.

### 1.2 The fix (the owner's answer of 2026-11-18: "a roll (and melee, a hit reaction, a cover entry) stays first person")

1. `src/halcyon/le3/engine_probe.cpp` `g_fpDefs` (`[MEVR]`, ASI builds only): four rows after TightAim, `SFXCameraMode_Roll`,
   `_Melee`, `_HitReaction`, `_EnterCover`, each the explore row's values (on, head hidden, (-35, 0, 65)). After the saved rows, so
   a player's `S0`..`S4` keys in `MELE3VR.ini` keep their states. `SFXCameraMode_Atlas` gets none (T35's, later by decision).
2. `src/plugin/HalcyonSequelBridge.cpp` `MevrSeams::ConstantFpEye`: an action camera (`vr::IsActionCamera`, ME3 only through
   `engine::adapter::kActionCameras`) takes the constant eye too, so each one's Offset is its own HookOffset minus the explore eye:
   Melee and HitReaction (-65, 0, 25) from their (-30, 0, 80), the eye 35 ahead and 55 above the `Camera` bone as exploring.
3. The blend. `SFXCameraMode_Interpolate` stores the destination's place relative to the source once, at its start, from the Offset
   the destination has then (research/38 B). The renderer writes a blend's destination when the blend starts (`[ME3BLEND3]`), a
   frame late; Combat and Explore keep the written Offset, but every knockback's `SFXCameraMode_HitReaction` is a new object
   (`_3`, then `_4`) and the melee's was back at the game's Offset at each stroke, so the first rows of every blend in showed the
   camera 140 units **ahead** of the eyes for 0.1 s, sliding back (the stored offset pointing from the old third-person place).
   ME1 corrects that stored offset (`MevrBridge::InterpolateDestinationWritten`, `vr::combat_stance::BlendLocationOffset`); ME3
   now has the same rule as the shared seam `MevrSeams::InterpolateDestinationWritten`, implemented with ME3's layout (LE3 SDK:
   `RotationOffset` +0x140, `LocationOffset` +0x14C, `From` +0x158, `To` +0x160, `bComplete` +0x17C; a mode's `m_pov` +0x98 and
   `Offset` +0xB4; ReflectCheck `CheckLe3CameraBlend`), called by the renderer right after it writes a destination; `[Hands]
   blendFix = 0` turns it off as on ME1. ME2's renderer prewarms every mode and doesn't call it; LE1 keeps its own name for now
   (a rename would change ME1's compiled code).

### 1.3 After (the same fixture, the same scripts; traces in `%LOCALAPPDATA%\MEVR\camera-trace-2026-11-28_13-*`)

| | before | rows only | rows and the blend fix |
|---|---|---|---|
| melee at a trooper in reach (`t34-melee-near.ps1`: `mevr setloc` 1.3 m from it, faced, replayed open left-hand strokes) | 110 behind, 44 aside, 0.5-0.6 s a stroke | the Melee camera at the eye (Offset (-65, 0, 25)); the blend in flashed 107-117 units ahead for 0.1 s | largest move from the eye **17 units** (one row), 55.0-56.1 above the pawn; `camera blend: ... (80, -44, 15) -> (-65, 0, 25) ... it would have jumped 152 units` |
| knockback 95 and blow 91 (`t34-knock.ps1`) | 150-190 behind, 1.2 s and 2.2 s | at the eye; each blend in flashed 140 units ahead for 0.1 s | largest move **14 units**, 55.0-55.8 above the pawn; two corrections of 190 units |

- The melee still lands as before: the same lines (`TryMelee (observed requested family action SFXCustomAction_RifleMeleeOne ...
  id 75)`, then `observed action left current slot`), the target trooper 0.6-1.6 m away; the game's own "impact not established"
  reads the same before and after (the fixture is in god mode and the impact observer doesn't see ME3's rifle butt land).
- The knockdown module's dip and hide are unchanged (`knockdown: ... hidden ... shown`); the eye stays 1.7526 m (`floor lock`).
- An eye snapshot inside the melee camera (rows only, `2026-11-28_13-04-37-465-left.png`): first person, the striking hand in
  front, the rifle in the right hand, the trooper below the view; before, AU8's snapshot showed Shepard's back.
- **ME2** has no such camera classes: its renderer and mod paths don't change (`kActionCameras` is ME3's, the new seam is
  never called by ME2's renderer); its Save 4 camera trace is in section 2.5.

## 2. The game's pause without window focus (T36)

### 2.1 What the sequels do (read from the installed SFXGame.pcc)

`tools/conversation-scan <cooked> <out> --game LE2|LE3 --script grep:FocusLoss --only SFXGame` finds one function on each:
`BioWorldInfo.Tick`. Both are ME1's: without focus (`!HasFocus()`), with `m_bAllowBrowserWheel` and a game mode that
`CanPause()`, the tick stops the storm (`GameModeManager2.TurnOffStormForPause`), sets `m_bPausedByFocusLoss` and freezes the
world; it unfreezes when focus comes back. ME2 writes `bPlayersOnly = TRUE`; ME3 calls `PauseGame(TRUE)`, whose body
(`BioWorldInfo.PauseGame`) is `bPlayersOnly = bPause` unless a multiplayer GRI says otherwise. So ME1's `game/FocusPause`
(a post-handler of `BioWorldInfo.Tick` that clears `m_bPausedByFocusLoss` and `bPlayersOnly` after the tick that set them,
`[Game] pauseUnfocused = 0`, the default) is right for both sequels as it is: no per-game adapter beyond the handles' reach.

### 2.2 What "focus" is

`BioWorldInfo.HasFocus()` (native) follows the game thread's keyboard focus (`GetFocus()`), not the foreground window: on the
fake headset the game's window is seldom in front (`GetForegroundWindow` belongs to another process) and `HasFocus()` still
answers true, because the window never received a deactivation since it was created. A real player's alt-tab, a click beside
the window or the headset's dashboard (which takes the foreground) clear it. That is why unattended ME3 runs animate at all, and
why research/57 section 10 saw 0 `UpdateSkelPose` calls in one run: that run's window had been deactivated once.

### 2.3 The check: `mevr focus` (ME2 and ME3)

- `mevr focus`: the module's state as JSON (`keepsPause`, `undone`, `ticks` of `BioWorldInfo.Tick` seen, `pausedTicks`,
  `inFront`, `hasFocus` from the native, `pausedByFocusLoss`, `playersOnly`, `allowBrowserWheel`).
- `mevr focus lose <s>`: the game thread's focus taken away (`SetFocus(nullptr)`, then `WM_ACTIVATEAPP`/`WM_ACTIVATE`/
  `WM_KILLFOCUS` to the process's own top-level windows) and given back after `<s>` seconds (`SetFocus` of the window that had
  it). Only the game's own windows are touched; no other program's.
- `mevr focus pause keep|undo|auto`: the session's choice over `[Game] pauseUnfocused` (keep: the game's own freeze, the "before").
- `mevr focus away <s>`: the real thing when the game is in front (a 1x1 window of the game's process takes the foreground,
  then gives it back); refused when the game isn't in front.

### 2.4 Measured

ME3, Firebase Dagger (`BioP_SPDish` by `me3-combat.ps1`), stretch `20261128-124254-828-LE3-beta13-me3`, `t36-focus-124959`; the
mod's 5 s heartbeat `arm IK writeback: idle (N UpdateSkelPose calls)` counts every skeletal mesh's pose update:

| | focused | 12 s without focus | `pausedByFocusLoss` / `bPlayersOnly` |
|---|---|---|---|
| the game's own pause kept (before) | 3,410 per 5 s | **0, 0** per 5 s | true / true |
| undone (`pauseUnfocused = 0`, the default: after) | 3,410 | 3,420, 3,411, 3,415 | false / false (372 ticks undone) |

### 2.5 ME2 (Save 4, Freedom's Progress; stretch `20261128-131416-935-LE2-beta13-me2`)

| | focused | 12 s without focus | `pausedByFocusLoss` / `bPlayersOnly` |
|---|---|---|---|
| the game's own pause kept (before) | 3,542 per 5 s | **1,190, 1,078** (the player's mesh still 154: `bPlayersOnly` ticks him alone) | true / true |
| undone (the default: after) | 3,542 | 3,519, 3,588, 3,565 | false / false (372 ticks undone) |

T34 on ME2 (no action camera classes): the same stretch's `mevr camera trace 10 me2-save4`, standing with replayed hands: the
game camera 35 ahead and 85 above the pawn on every row (largest move 0.0 units), as lane HIT1's trace of 2026-11-26 on main
(`camera-trace-2026-11-26_12-47-30-refuse.csv`: 35 ahead, 85 up); the only camera mode `SFXCameraMode_Combat` (HookOffset
(-30, 0, 100), Offset (-65, 0, 15)).

## 3. Thespian's skip on the sequels (T48)

### 3.1 The route (read from the installed SFXGame.pcc)

ME1 skips a spoken reply's own line with `BioConversation.SkipNode()` once the player is the speaker and `m_nSelectedReply`
names the reply, and silences it before that with its ISACT voice place (gain 0 on the player's actor). The sequels' audio is
Wwise: ME1's voice place isn't there. `SkipNode` is: `tools/conversation-scan ... --script grep:SkipNode --only SFXGame` shows
that the player's own skip of a line is that call on both sequels (ME2's `BioSFHandler_Conversation.HandleEvent` case 1:
`m_oCurrentConversation.SkipNode()`, a `ConvError` sound when it refuses; ME3's `BioSFHandler_Conversation.SkipNode` ->
`BioConversationController.SkipNode()`), and a wheel pick is `SelectConversationEntry` followed by that same skip (ME2 case 2,
ME3 `SelectEntry`). So the sequels keep ME1's pending commit as it is (`TickPending`: the skip when Shepard's line has started,
up to six ticks, never an unskippable reply), with `kSkipSpokenReply` on for them too; there is no mute before it, so a line's
first tick or two may be heard. ME1's code is unchanged (its preprocessed `Thespian.cpp` equals main's).

ME3's own pick stays its movie's commit, `BioSFHandler_Conversation.SelectConversationEntry` (lane FPC's choice: `SelectEntry`
would also skip the other person's last words), and the pending commit then skips Shepard's line with ME3's `SkipNode`.

### 3.2 ME2 by script: the skip, and the same plot as the stick

Stretch `20261128-131416-935-LE2-beta13-me2`, `load.ps1 -Save John_12_Soldier_190924_4ee650d\Save_0036.pcsav` (the Normandy),
Samara's conversation fired by its own start (`mevr instances SFXGame.SFXSeqAct_StartConversation
Dialog_Samara.SFXSeqAct_StartConversation_0`, `mevr activate 0 0`), `mevr thespian on`; at each wheel, once the other person's
line had ended, the first offered card taken: once **spoken** (`mevr thespian say <its line>`: the matcher, ME1's commit
`QueueReply`, the skip), once from the same save **by the stick** (`mevr thespian stick <position>`: the handler's
`SelectConversationEntry`, Shepard's line played); a runner save after each (`mevr save 990`, `991`). Folders
`t48-samara-say-*`, `t48-samara-stick-*`.

- **ME2's srText fix (a8099b26) seen:** `thespian: a wheel to speak: 2 cards of 3 replies` (the cards carry Shepard's lines; the
  first wheel had been "a menu, every reply a label only" before it), the panel shown, the game's wheel hidden.
- **The skip, every spoken reply** (four wheels: "I wanted to check in.", "I'm interested in hearing more about asari justicars.",
  "What role do you think justicars have in asari society?", "I should go."): `Shepard's line started: SkipNode skipped it (try 1)`
  31-32 ms after the commit, the other person's next line 125-141 ms after it (ME1: 125-172 ms), or the conversation's end.
- **The plot:** `python tools/le2-save.py diff Save_0990.pcsav Save_0991.pcsav`: only `seconds_played` and the timestamp differ.
  Against Save 36 both runs changed the same plot booleans 3268, 3281 and 4937, integers 257 and 275 and a codex page.
- Not run: an Investigate reply (ME2 offers topics only once the stick opens its submenu; the first-card rule took the main
  wheel's ordinary reply each time), an interrupt, a WAV through the recognizer (`mevr thespian feed`): the matcher was given
  the line's text, as research/70's step 2.

### 3.3 ME3 by script: the reader yes, a spoken commit no

`load.ps1 -Game LE3 -RendererPreview -Save John_12_Vanguard_021024_46e6e39\Save_0090.pcsav` loads into the Citadel's docking
conversation (the load "times out" waiting for gameplay: it sits in the wheel). There, `mevr thespian on`, `cards`: the six
transit replies with their lines ("Presidium Commons." -> "I need a cab to the Presidium.", ...; all `unskippable`, so a pick
there would play anyway); `mevr thespian pick 0`: refused, `the host's spoken-input lease is not held: no input focus in the XR
session ...`. The fake headset's XR session never has input focus (research/le3-dialogue-cinema.md "Native dialogue reader
and focus refusal"), and the lease is the guard that keeps a hidden choice from committing: it stays. So ME3's spoken commit and
its skip are the headset's to see (notes/headset-checklist.md); the skip's call is ME2's code path with ME3's `SkipNode`, which
lane EXIT3 already called by script on ME3 (`mevr convo exit skip`, research/conversation-exits.md).

