---
type: Report
title: "Holster quick grabs, the weapon-away cast lockout, the gun toss revert, Ghidra project sharing"
description: "Holster quick grabs, the weapon-away cast lockout, the gun toss revert and sharing the Ghidra project between sessions: state, checks and how to resume."
tags: [paused-work, holsters, weapons, ghidra]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# Holster quick grabs, the weapon-away cast lockout, the gun toss revert, Ghidra project sharing

- Session: the holster-draw session (local_a5aef83a-11cb-490c-8e4f-779cbe386749); Written: 2026-11-30

**Finished: everything is on main with nothing uncommitted.** The last landing is `4c114eb2`. What is still open is only
the owner's headset check and one question about the sequels (below).

## Goal

The owner's words, 2026-11-26:
- "I think I want to revert the change for allowing guns to drop." That means the gun toss, which isn't worth having
  without an Alyx-style pull.
- "We also need to improve the draw experience for weapons. I found if I quickly did a grab on my body after the
  vibration positively registered that the gun wouldn't be drawn. I had to be much slower and deliberate."
- Later the same day: "Can you unlock it from the other session? This is a consistent problem where it's unnecessarily
  blocked even though the other session is inactive." This is about the Ghidra project lock.

## State

Landed on main, all four ancestors of main `913f6d02`:

1. **`4a4a85ae`: the gun toss removed.**
   - Deleted: `src/core/ik/GunToss.*`, `src/game/GunToss.*`, `tests/GunTossTests.cpp`, and their hooks (BonePose's prop
     path, Weapon's `SetOutOfHand`, `kFlagNoRightTrigger`).
   - CHANGELOG Unreleased says "The gun toss is gone". research/89 section 9 records it as built and removed.
2. **`a072fff2`: quick grabs draw.**
   - The grab buffer is in `core/ik/BodySlots`:
     - `Input::grabBufferS` defaults to 0.2.
     - `Step::buffered` is `None`, `Late` or `Early`, with `bufferedS`.
     - `Machine::SqueezeAt`; the members are `lastSlot_`, `sinceLeft_`, `lastSlotHolstered_` and `earlyAge_`.
     - Late: a squeeze up to 0.2 s after the hand left a slot takes that slot's gun.
     - Early: a squeeze begun up to 0.2 s before the hand reached the slot, still held, takes it on entry.
     - There is no late redraw from a slot the gun was just holstered into.
   - The setting is `[Holsters] grabBufferS`, clamped to 0..0.5 (`game/HandCalibration`).
   - On ME1 a grab's draw is followed until the game takes it (`game/Holsters` `DrawWait` and `FollowDrawWait`):
     - The click comes when the gun is in hand, not when the draw is asked.
     - `SwitchToWeapon` is asked again every 0.1 s while the grip holds, for up to 4 s, then the refusal buzz plays.
     - What blocks the draw is logged (`DrawBlocker`: the behaviour's `m_oCurrentModalActive`, a `BioActivePower` and its
       `m_ePowerState`).
   - Each visit to a slot logs `holsters: right hand entered/left ...` with the hand's offset from the slot's centre in
     the body frame and the grip's peak.
   - Tests: `tests/HolsterGrabBufferTests.cpp` (`RunHolsterGrabBufferTests`). ReflectCheck has rows for `UBioActivePower`
     and its three fields.
3. **`b2f0296e`: Ghidra sessions share the project.**
   - `tools/ghidra/mcp_server.py` (new) wraps GhidraMCP 2.0 headless with `OnDemandBackend`:
     - The project opens on the JVM's main thread at the first tool call.
     - It is saved and closed after `--idle-minutes` (10) without a call.
     - A locked project is reported to that call ("another Claude session's Ghidra server or decompile.ps1 has it"), and
       the next call tries again.
     - The JVM starts before the MCP thread; started lazily, it hung.
   - `tools/ghidra/mcp.ps1` runs it with `-IdleMinutes`. Its old `Assert-ProjectFree` refusal is gone.
   - Docs: `tools/ghidra/README.md`, `CLAUDE.md`, the `native-code` skill, and the gotcha
     `docs/knowledge/gotchas/ghidra-project-held-by-an-idle-session.md`.
4. **`4c114eb2`: a weapon-away cast no longer keeps Shepard busy for 3 s.**
   - The cause, read with `tools/ghidra/decompile.ps1`:
     - `BioActivePower`'s per-tick update is its vtable `0x12D7F58`, slot 0x2E0, at `exe+0xBF11A0`.
     - In `BIO_POWER_FINISHED` (4) it waits a fixed 3.0 s while any of six animation flags is set (`+0x11C` mask 0x3F0:
       `m_bPlayCastingAnimation`, `m_bPlayReleaseAnimation`, `m_bPlayUsingAnimation`, `m_bCancelAnimations`,
       `m_bBlendInPowerAnimations`, `m_bBlendOutPowerAnimations`).
     - With the weapon away no casting animation plays to clear them, so the pawn stayed the power's for 3.6-3.7 s after
       the cast. Every grab in that time drew nothing.
   - The fix is `game/PowerWheel` `TickUnarmedFinish()`, called from `TickUnarmedRelease`:
     - After an LE1 weapon-away cast (`AfterCast` sets `gUnarmedCastAt` and `gUnarmedWatchUntil`, a 6 s watch), once the
       player's `BioActivePower` is finished, the mod clears those flags with journalled `WriteBool`s. This is what the
       update does itself when its 3 s run out.
     - Console: `mevr powerwheel unarmed finish on|off`.
     - Log: `power wheel: the weapon-away cast's power finished X s after the cast: N of its animation flags cleared`.
     - ReflectCheck has the six `SDK_BOOL` rows.
   - The docs are research/19 section 14 ("Why a weapon-away cast kept the pawn busy 3 s, and the fix"), the notes in
     research/55 and research/73, CHANGELOG, CLAUDE.md's holster bullet, docs/trilogy-plan.md T25, ledger G08 and the
     headset checklist.

Branch and worktree: the `holster-draw` worktree has been removed and nothing is left uncommitted.

Installed: at the time, ME1 got `0.4.1+4c114eb203` (build-mono). Any install from main since then includes all four
commits.

Follow-ups other sessions have landed since, for context:
- `5b63f38d` (lane BETA12, 2026-11-28) ported `DrawWait` and `FollowDrawWait` to ME2 and ME3. research/19 section 14
  "The sequels" covers it.

## Verified

- **Offline:** ctest passes, including `HolsterGrabBufferTests` for the late buffer, the early buffer, no redraw after
  holstering, and the buffer at 0. build, build-mono and build-trilogy all build. check-spdx and check-okf pass.
- **On ME1's fake headset**, at UNC20 with a ring of 16 soldiers at 12 m (`power-arena.ps1 -Here -Count 16 -DistanceM
  12`), replayed hands from `make-walk-recording.py` (`rat@X@Y@Z+grip`), `mevr powerwheel biotic push` for Throw, and
  `TryHolster`:
  - Late and early buffered grabs drew. The early trial needs the hand placed right after the slot is read.
  - A grab during the 3.6 s lockout before the fix waited it out and drew with the click.
  - After the fix (run 6), the power was finished and cleared 0.59, 0.63 and 0.61 s after three casts.
  - A draw asked 1.04 or 1.54 s after the cast was in hand at once (3.7 s before the fix).
  - A draw asked 0.52 s after the cast, while Throw was still casting, was taken 0.17 s later.
  - Each Throw still threw its target (physics 1 to 10, damage), as before.
  - The session folders have been pruned by `prune-run-data.py`. The numbers are in research/19 section 14.
- **Ghidra:** two servers were tested at once. The second was refused while the first held the project and got it once
  the first closed. A session idle since 11/23 held the lock; its server alone was stopped, and that session itself was
  left running.

## Not verified / known problems

- **Nothing has been tried in the owner's headset:** the quick grabs at both hips and both shoulders, the buffer's feel
  (no draw the player didn't mean, such as a hand brushing a slot while the grip closes for something else), the click
  arriving with the gun, and drawing about 0.5 s after a weapon-away cast. This is in `notes/headset-checklist.md`, under
  the line dated 2026-11-26 "quick grabs at the holsters".
- **The hip slots' placement for the owner:** every entry in the owner's 21:32 session on 11/26 was at the slot's edge,
  0.12-0.14 m from the centre. The next session's `holsters: right hand entered/left` lines will say which way the hand
  sits. Move `[Holsters] hipRight`/`hipLeft` by that, if it is consistent. This is research/19 section 14 "Open".
- **The weapon-away lockout fix is ME1's only.** It hasn't been checked whether ME2's or ME3's powers hold the pawn the
  same way after a weapon-away cast. BETA12's draw-follow will wait such a hold out for up to 4 s, but nobody has measured
  it.
- **Ghidra:** a session started before `b2f0296e` keeps its old server until it restarts. That server is harmless (it
  failed at start and holds nothing), but its Ghidra MCP tools stay failed. `decompile.ps1` works meanwhile.

## To resume

1. Read research/19 section 14, from "Quick grabs" through "The sequels" and "Open", and the gotcha
   `ghidra-project-held-by-an-idle-session`.
2. After the owner's next headset session, run `tools/mevr-log.ps1`, or grep `LE1MEVR.log` for `holsters: right hand
   entered`, `holsters: right hand left`, `holsters: draw` and `power wheel: the weapon-away cast's power finished`. Then:
   - Tabulate the entry and exit offsets per slot.
   - If the hand sits consistently off the centre at a hip, move `hipRight`/`hipLeft` by the mean offset. These defaults
     are in `game/HandCalibration`; get the owner's yes first, since it is a player-facing default.
   - If the owner reports draws they didn't mean, lower `[Holsters] grabBufferS`. The test is
     `tests/HolsterGrabBufferTests.cpp`.
3. For the sequels' question, use the sequel-run skill: on ME2 or ME3, cast a power with the weapon away and grab at once,
   with `tools/le2-halcyon-run/draw-follow.ps1`. Read how long the draw waited, from the log line with the time from the
   grab when a later try took.
   - If it waits about 3 s, read that game's power update with `tools/ghidra/decompile.ps1` the same way as research/19
     section 14 did for ME1.
   - Generalise `TickUnarmedFinish` through the game adapter. Don't copy it (the trilogy ledger rule).
4. The closing check is the owner's verdict on the checklist line. Then delete the line and write the result in
   research/19.

## Waiting on the owner

- **Do quick grabs feel right in the headset?** Options: (a) yes, keep 0.2 s; (b) draws I didn't mean, so lower the
  buffer (0.1 s); (c) still misses, so raise it (0.3 s) or move the hip slots.
- **Is drawing about half a second after a weapon-away cast right?** Options: (a) yes; (b) the gun should come at once
  even mid-cast. That would need ending the power's action earlier, which risks the cast; it is not built.
- **Move the hip slots to where your hand actually sits?** Options: (a) yes, by the measured offset after your next
  session; (b) keep them where they are.
