---
type: Gotcha
title: A button the mod claims on its press reaches the game for one frame
description: The host builds the game's pad from the flags the mod sent on its previous tick, so a button kept from the game only from the tick the press is seen still reaches the game on the press's first frame; claim it while it would be yours, before the press
tags: [input, gamepad, host, mod, powers]
status: stable
timestamp: 2026-11-24T07:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-24T07:30:00Z }
bitten: [2026-11-23]
---

# Symptom

| wording | where |
|---|---|
| every biotic gesture with a power refused `... is still cooling down (91% to go)` though nothing of ours had cast; "ready again" right after each | ME2, biotics by gesture under a replayed left hand (research/88 section 11, 2026-11-23) |
| `[MEVR-CROSSHAIR] tag=PowerWheel panel=...` 3 ms after `power wheel: biotics: the left trigger is the focus` | the same run: the game's own power UI answering an LB it should never have seen |
| nothing visible | ME1: the same leaked LB was a weapon-swap tap (`TrySwapWeapon`), unnoticed in a passing run |

# Cause

The mod decides each tick which controller inputs the game may see (`gamepad::Options`, filled by every module's `AdjustPad`
through `game/SupportGrip`) and sends them as flags; the host's XInput hook builds the pad from the **last flags it received**
(`plugin/PadMerge` `Options`, fresh for `kInputMaxAgeMs`). A module that sets `leftTriggerShoulder = false` only once it has seen
the trigger pulled (`gBioTriggerOwned` latched on the press) sends that flag a tick after the press, so the press's first frame
goes to the game with the old flags: as LB. On ME2 an LB press casts the game's mapped power, which started the shared cooldown
under every gesture.

# Check

- The game reacting at the moment of the press: its UI or a cast in the log within a few ms of the mod's "claimed" line, a
  cooldown already running when the mod's own cast is asked for.
- `mevr calltrace 5 <power|wheel|swap>` while a replay presses the button: a game function called on the press frame.

# Fix in place

`game/PowerWheel`: `gBioTriggerArmed` (Biotics equipped, on foot, no menu, the wheel shut, the hand off the gun, the squad's wheel
shut: a pull now would be the biotics') is decided every tick, and `AdjustPad` withholds LB and LT while armed and not pulled as
well as while owned; a pull that began unarmed stays the game's to its end. Any new claim of a button: decide it from the state
that makes the button yours, before the press, not from the press. Squad weapons' `menu::OwnTrigger` (ME1's left trigger opening the game's weapon wheel
itself) also latches on the pull: whether its first frame reaches ME1 as an LB tap (`TrySwapWeapon`) is [verify].

# Citations

- [research/88 section 11](../../../research/88-biotic-gestures.md): the ME2 runs before and after the fix.
- `src/game/PowerWheel.cpp` (`gBioTriggerArmed`, `AdjustPad`), `src/plugin/PadMerge.cpp` (`Options`, `Merge`).
