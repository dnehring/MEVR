---
type: Report
title: "ME2 first-person conversations: the black box, the per-shot lighting, Jacob's turn-away"
description: "ME2 first-person conversations on Lazarus: the black box round the view, the director's per-shot lighting and Jacob's turn-away: what was fixed, what is open."
tags: [paused-work, conversations, me2, lighting]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# ME2 first-person conversations: the black box, the per-shot lighting, Jacob's turn-away
- Session: ME2 conversation black box (local_ id of this session: started from local_c87bd964-5699-47d4-b996-ca20b61ea26e); Written: 2026-11-30

## Goal
Fix the owner's ME2 reports from Lazarus (the first meeting with Jacob, first-person conversations held in the world): "a black
box around my eyesight", "different lighting applied to him ... on a cadence", and "Jacob ... as if he was walking backward
and then stood up back to his position". Fix in the shared system, not per scene.

## State
- **aaa02837** (on main): the black box. Two causes: `game/SequelConversationWorld` took the held view's FOV from the
  director's shot (23.9 deg, clamped to 60) instead of the view on foot (70); ME2's renderer (`src/halcyon/le2/calcview_hook.cpp`
  `ApplyFov` and the fill at the source) keeps any narrow no-weapon view raw as a cutscene (`[FOVEXIT] narrowNoWeapon`), so a
  60 x 36 deg window was declared. Fix: a view held by `MevrSeams::WorldViewHoldBegin` (thread-local `t_mevrWorldViewHeld`)
  fills like a view on foot; the placement keeps `gFootPov.fov`. Research: research/le2-conversations-in-world.md section 19.
- **76d063b1** (on main): the per-shot lighting. New module `src/game/SceneLighting.{hpp,cpp}`: while a conversation is placed
  in the world, every live `SFXGame.BioEvtSysTrackLighting` gets `Engine.InterpTrack.bDisableTrack = true` (rechecked at most
  once a second), restored at the conversation's end. Called from `SequelConversationWorld` (`Hold` in the per-tick placed
  block, `Release` in `End`). Setting `[Cinematics] worldLighting` (0 default = withheld, 1 = the director's lighting).
  ReflectCheck rows `CheckSceneLighting`; docs/systems/conversations-world.md; parity ledger regenerated, G36 row noted.
  Research section 20.
- **2026-12-03** (the owner saw no change on Jacob, 2026-12-02): the hold came too late, after the first line's key had lit him
  (research 20.1a). Now `Hold` from the conversation's first tick, each person's light from before the key written back
  (`InitialLightingData` into the `BioDynamicLightEnvironmentComponent`), and `Watch` logging each person's light (ME1 too,
  measure-only). The camera colour grade tried in 58e7ee86 (`game/DirectorGrade`) removed: no game's cameras carry one.
- Installed: the owner's play-latest install (0.5.0+aab58ab44f) has aaa02837, **not** 76d063b1.
- Nothing uncommitted from this work in the shared checkout.

## Verified
- build-trilogy, build-mono and build (with mevr-tests) all build; ctest 96/96 after the ledger regeneration
  (`python tools/parity-ledger.py --check` up to date).
- The black-box cause from the report `2026-11-29-193916-LE2` snapshot JSON (`stereo.submitted` FOV +-30 x +-18 deg vs the
  runtime's ~95 x 100) and the log (heartbeat FOV 70 on foot, 23.9 in the scene).
- No game run of either fix; no headset check.

## Not verified / known problems
- The black-box fix not yet seen in the headset (expected: a held ME2 conversation's snapshot `stereo.submitted` FOV equals the
  eyes', no `[FOVEXIT] reason=narrowNoWeapon` in `MELE2VR_Log.txt` while held).
- The lighting cause is inferred from the game's data, not seen: the track's existence and the cut cadence in report
  `2026-11-29-203333-LE2`. Not the camera's post-process: no camera in any game stores a grade (research 20.1a); the
  key's light is (a cyan key, a 4x rim aimed from the camera).
- `SceneLighting` walks GObjects (~155k objects) once a second while held: cost not measured.
- **Jacob turning away (not fixed):** report `2026-11-29-204118-LE2`, conversation `procer_techpwrs_tutor_a_d`: the circle walked
  Jacob to his place facing the player (-74 deg), then the stage's facing for his mark turned him 158 deg away (audit
  `speaker-behind`). The sequels have no body re-face (ME1's `worldTurn`, `cw::MayReface`, `StageFacingForPlayer` in
  `game/ConversationWorld.cpp`); ledger G36. The owner said "Not now" to porting it (2026-11-29).

## To resume
1. Read research/le2-conversations-in-world.md sections 19 and 20, docs/systems/conversations-world.md, ledger row G36.
2. Install latest for a check: `tools/play-latest.ps1` (or the skill `sequel-run` on the fake headset; one game run at a time,
   `tools/le2-halcyon-run/run-lock.ps1`; back up saves first).
3. Black box check: a held ME2 conversation (Lazarus, Jacob), snapshot JSON `stereo.submitted` FOV = eye FOV.
4. Lighting check: log `scene lighting:` (tracks withheld, `X's light before the director's`, `relit by the director`) and
   `conversation world: Jacob's light:`; snapshots of the speaker across a cut, A/B with `[Cinematics] worldLighting = 1`. If the
   rim still swings, A/B `[Cinematics] worldCamera = 1` (research 20.1a). No camera post-process grade exists (20.1a).
5. Re-face (when the owner says yes): port ME1's eased body re-face (`worldTurn`, `cw::MayReface`, `StageFacingForPlayer`,
   `cw::StepAttention`) into `game/SequelConversationWorld` as the shared core plus the sequel adapter; check with the audit
   (`speaker-behind` gone) on `tools/sequel-conversation-audit.ps1 -Game LE2`.

## Waiting on the owner
- Headset: does the Jacob conversation now fill the view (no black box)? (yes / still boxed)
- Headset: does the speaker's lighting still change at cuts after 76d063b1? (gone / still changes → try post-process)
- Port ME1's body re-face to ME2 and ME3? (yes, now / later; answered "Not now" on 2026-11-29)
