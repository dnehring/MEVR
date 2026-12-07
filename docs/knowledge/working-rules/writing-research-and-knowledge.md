---
type: Playbook
title: Writing research and knowledge
description: Where findings go and how they are written so the next session can act on them - recurring problems into the gotchas bundle with every date they bit, research logs written as implementation guides a smaller model could follow, and the other kinds of documentation in their own places.
tags: [process, documentation, research, gotchas]
status: living
timestamp: 2026-12-07T02:09:43Z
generated: { by: claude-code/opus-5.5, at: 2026-12-07T02:09:43Z }
---

# The setting

The next session to pick a problem up may have none of this conversation, and since 2026-11-12 it may be a smaller model
(the owner switches models during the project). What it knows is what was written down, so each kind of finding has one
place, and each place is written to be acted on.

# Recurring problems go into the gotchas bundle

**When a problem comes back in another guise, or a fact cost hours and nobody would guess it from the code, write it as a
gotcha in `docs/knowledge/gotchas/`; before investigating a familiar-sounding symptom, read the gotchas index; when one
bites again, add the date.**

- Set by the owner on 2026-10-30, after motion blur in stereo bit for the third time (2026-10-07 judder, 2026-10-23
  shimmer, 2026-10-28 "assets shift in different directions"), each time under a different report and each time
  re-diagnosed from scratch ([the gotcha](../gotchas/motion-blur-in-stereo.md), bitten twice more since). The owner chose the
  [Open Knowledge Format](https://okf.md/spec/).
- How: [How to add a gotcha](../how-to-write.md) (named for the mechanism, a symptom table with every wording, `bitten`
  dates that are only ever added, the fastest check, the fix in place). Read [the gotchas index](../gotchas/index.md)
  first; when one bites again, add the date to `bitten`, the new wording to its symptoms, a line to the bundle's log, then
  fix the fix. Check with `python tools/check-okf.py docs/knowledge` (ctest `mevr-okf`). CLAUDE.md's "Gotchas" keeps only
  short forms that point here.
- When a gotcha is a command that keeps failing, also add a row to `tools/hooks/rules.json` (a hint with the fix, or a
  deny for a command that is never right) and a case to `tests/HookGuardTests.py`
  ([agent-workflow](../../../.claude/skills/agent-workflow/SKILL.md) section 6).

# Research logs are implementation guides

**Write a research log (`research/NN-*.md`) so that a less capable model could implement the change from the log alone.**

- Set by the owner on 2026-11-12, at the start of Thespian mode's phase 0 ("given our usage of this model").
- What it holds: exact engine names and signatures; the files to create and where to wire them; the commands to run; data
  formats; numbered steps in build order; what each step logs; what is still **[verify]** and the check that settles it;
  the exit test for each step. Define the words used, and give every number with the command that produced it.
- How: for a multi-phase feature, write it as a guide from the first phase on, and keep it current in the same commit as
  the code. The pattern is [research/70](../../../research/70-thespian-mode.md): "Words used", "The tools" with commands,
  each algorithm's spec with its constants, and an "Implementation guide" with one step per build increment. Lane briefs
  follow the same rule ([agent-workflow](../../../.claude/skills/agent-workflow/SKILL.md) section 7).

# Everything else has its own place

**A system's design and settings go into its file in `docs/systems/`, sourced findings into `research/`, a problem that
bit twice into the gotchas, a procedure into a skill, and only a rule every session needs into CLAUDE.md.**

- Why: every session reads CLAUDE.md; it had grown to 286 KB by 2026-11-27, and ctest `mevr-claude-md` now holds it to a
  budget. The map from systems to files is CLAUDE.md's "Systems" table; the rule is section 6a of
  [agent-workflow](../../../.claude/skills/agent-workflow/SKILL.md).
- Resuming paused work starts at [the paused-work page](../workstreams/paused-work.md); a landing that moves a stream
  updates its page and row in the same commit.
- Unverified engine assumptions are marked **[verify]** and tracked in
  [research/08](../../../research/08-ue3-hypotheses.md) until confirmed or refuted.

# Citations

- [CLAUDE.md](../../../CLAUDE.md) "Layout and workflow" and "Gotchas".
- [agent-workflow](../../../.claude/skills/agent-workflow/SKILL.md) section 6a "Where documentation goes".
