---
type: Playbook
title: Evidence first, and the owner's time
description: How a change is judged and how the owner's headset time is spent - same-pose measurements over impressions, snapshots and an image oracle instead of guess-and-ask rounds, one verdict request per headset show, the build handed over before the tests, and process suggestions only when they relieve a shared bottleneck.
tags: [process, evidence, measurement, headset, owner]
status: living
timestamp: 2026-12-07T02:09:43Z
generated: { by: claude-code/opus-5.5, at: 2026-12-07T02:09:43Z }
---

# The setting

The owner is the only person who can put on the headset, and headset time costs them real discomfort (they left two
sessions for motion sickness on 2026-10-25). Most questions don't need them: the test loop shows what each eye sees,
replays a pose and measures frame time with nobody in the headset (skills
[test-loop](../../../.claude/skills/test-loop/SKILL.md) and
[perf-measurement](../../../.claude/skills/perf-measurement/SKILL.md)). These rules say when to use the machine and when
to use the owner.

# Measurements over the eye

**When a change can be measured at one pose, the verdict is the measurement: state it with its numbers and don't ask the
owner to judge it in the headset.**

- Set by the owner on 2026-10-26, after a float-backbuffer verdict: "if we have legitimate measurements then we don't need
  to use my eye to judge". A same-pose comparison is also more reliable than an impression.
- How: the same paused pose or the same replayed head motion, A against B in alternating rounds, and a baseline pair for
  the noise floor (`tools/perf-ab.ps1`, `tools/measure-levers.ps1`, `tools/perf-matrix.ps1`; picture damage with
  `tools/perf-picture-diff.py`). Offer the headset only for what can't be captured: comfort, the feel of latency.
- Record negative results honestly; a lever that measured as a wash doesn't ship.
- On the fake headset, compare render work, draws and the over-budget share, never the frame rate: with nobody at the
  machine the null driver paces games at about 31 fps and the GPU idles at a low clock
  ([gotcha](../gotchas/fake-headset-thirty-fps-gpu-idle-clock.md)).

# Visual bugs: reproduce and judge with an oracle, then ask once

**Chasing a picture problem, don't flip a lever and ask "is it gone?" round after round: get a reproducible place, an
oracle that flags the bug, and bring the owner in once, to confirm a fix the oracle already passed.**

- Bit 2026-11-30, ME2's door panel that differed between the eyes: five headset round trips of one guess each. The owner
  called it a shotgun approach and lost confidence ("I'm just pretty much sitting, waiting for you").
- How: a save at the place (the run tools load it by script), snapshots through the request file (`tools/snapshot.ps1`,
  or a burst judged by `tools/eye-pair-check.py`, [research/112](../../../research/112-eye-pair-check.md)), and reasoning
  from what the symptom can and cannot be before picking a lever (culling can hide a mesh but never move it).

# Verify headset stereo before accepting a change to eye submission

**For a change to how the eyes are rendered or submitted, show sustained stereo with a tracked headset while the head is
still and while it moves. Record wearer acceptance separately from the measurements.**

- The owner called out the missed gate on 2026-12-05 after ME2 Hybrid Stereo flashed flat while they stood still, even
  though the fake-headset pistol sweep had looked promising. Record the runtime, stereo mode and eye sizes. Use a
  protected, off-head run to inspect the submitted pairs and check rejection and recovery before asking anyone to wear
  it. If a rejection follows a clipped render, verify that the recovery preserves stereo depth. Capture the same scene
  with the head still and moving, and report those results before requesting a wearer verdict on comfort or stability.
  [AFW recovery gotcha](../gotchas/hybrid-warp-rejection-collapses-stereo.md),
  [first physical-headset report](../../../research/78-metric-stereo-multiview.md#first-physical-headset-report--2026-12-05).

# During the owner's headset sessions: ask once, and let watchers watch

**Ask for a verdict once, after a show has finished, then wait until the owner speaks. Background watchers may notify
you but never start game actions on their own.**

- Bit 2026-11-19 (an ME3 session): a watcher matched a start-up log line and streamed a scene's level into the title
  screen (an endless load), and the owner called repeated verdict requests "a waste of both of our time": they have to go
  through the whole sequence first.
- How: a watcher may start a game action (stream a level, fire a conversation, play a clip) only when the owner asked for
  exactly that automation, and its readiness check must be strict: a fresh process, the target level loaded, on foot, a
  head-tracked view, held for a while.

# Hand the owner the build first, run the tests after

**When the owner is waiting to try something, install it as soon as it builds; run the test suites while they play.**

- The owner, 2026-11-07: "I just want to try it out when it's done rebuilding, you can run the tests after I'm in game".
  Waiting on the suites cost them minutes each iteration.
- How: `tools/play-latest.ps1` builds only the install's targets and runs the tests only with `-Tests`, so the default
  already follows this rule; run `ctest` in the background afterwards and report failures. Still commit and land only
  what passed (every lane runs the tests before it lands). See
  [builds, deploys and the checkout](builds-deploys-and-the-checkout.md) "Play builds".
- Every hand-over says the landed hash, whether it is in the installed build (`tools/mevr-status.ps1 -Has <commit>`),
  which new features are off and their switch, and what still needs the headset (`notes/headset-checklist.md`)
  ([agent-workflow](../../../.claude/skills/agent-workflow/SKILL.md) section 8).

# Suggest process changes only for the shared bottlenecks

**Offer a workflow or tooling change only if it helps the whole multi-lane workload, and say which shared bottleneck it
relieves and by roughly how much.**

- The owner, 2026-11-29, after an offer to speed up one lane's game sessions with the game's speed control: "I'd only
  recommend changes which could help overall progress for multi lane workloads". A few minutes saved for one lane is
  noise.
- The shared bottlenecks: the single game run at a time, build contention, the owner's headset time, landing on main.
- How: name the bottleneck and the gain (game minutes per lane, lock waits, build minutes). Moving a check off the game
  (offline tests, recorded scenes, the scene ledger) usually beats making game runs faster.

# Citations

- [docs/systems/performance.md](../../systems/performance.md) "Frame timing, measuring without a person, the render levers";
  [docs/development-approach.md](../../development-approach.md) (letting Claude see the game through the test loop).
- [research/93](../../../research/93-agent-workflow.md): the owner's most frequent questions ("is it in my build?", "is it
  stuck?") and the tools that answer them.
