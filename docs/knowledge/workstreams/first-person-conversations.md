---
type: Workstream
title: "First-person conversations: composition"
description: Where people stand in a first-person conversation on the three games - the formation where everyone sees everyone (on main), clusters round the speakers with authored formations kept by rule (lane FPC10, on a branch, unlanded), the squad on the shape, and the owner's decisions that bind it.
tags: [conversations, first-person, staging, me1, me2, me3]
status: draft
timestamp: 2026-11-22T15:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-22T15:00:00Z }
---

# The goal

First-person conversations (experimental, off by default; the 3D cinema screen is the default) should feel like standing in
a real group: the player is never moved by the game outside a black screen, people walk with the game's own AI, the game's
own head and arm animation is kept, and nobody stands in a line.

# The owner's decisions (binding)

- 2026-11-10/11 (headset): no pivoting; a conversational circle people walk into when they speak; the player keeps their place;
  scenes with authored places keep them (Kirrahe's speech).
- 2026-11-22: "when we have people who are placed that are starting mostly stationary, we need to all be forming a type of
  triangle, octagon, square, where we can all see each other in view."
- 2026-11-22: "We shouldn't have situations where lines form ... people likely form in clusters around primary speakers ... if
  there's 5 speakers they could do like 3 x 2, the focus is speaker visibility and naturalism."
- 2026-11-22: a formation the scene authors on purpose (Kirrahe's speech) is never changed "in any capacity".
- 2026-11-22, on FPC10's list: bystanders outside the conversation (Fist's guards by Wrex) form small groups of their own;
  seated people keep their seats and look at the speaker as far as they can unless a hard animation drives the head; an
  audience the scene faces at a speaker is kept (the drop's crew facing Anderson; the drop stays by the Mako); a group the
  scene points at Shepard faces the player (Tali's quarians, guns drawn: "I'm the threat").

# What is on main

- **The formation** (lane FPC9, landed 56728be3; research/69 item 46): `cw::MakeFormation`, a ring through the player and the
  conversation's owner (a triangle for three, a square for four, a ring for more); `cw::SeeEachOther` (20 degrees) decides who
  already stands well; the squad on the ring by the least walking (`cw::FreePlaces`, `cw::AssignSpots`, `cw::JoinCirclePlace`),
  held by the squad's HOLD formation; ME2 and ME3 through `game/SequelCircle.inc` (`FormSequelCircle`).
- **The audit's `in-a-line`** rule (`tools/scene_audit.py`): it found lines in 122 older records (Girard, Zabaleta, the comm
  room, the drop, ME2's Tali, ME3's refugee leader).
- **Remote shots on the 3D screen by default** (d90d0d1e; see [Cutscenes in first person](cutscenes-in-first-person.md)).
- Checked on the fake headset: ME1's regression set 12 of 16 clean (Girard's group now a square; Zabaleta's Garrus stops 2 m
  short of his place, so a line remains: the AI's arrival, not the rule); ME2's Tali reintroduction a ring of 5.

# Lane FPC10 (stopped 2026-11-22 by the owner's quota; landed as it stood in 96da634d and installed, its item renumbered 48)

Branch `worktree-agent-a9bd2e8dd954d0ada` (worktree `.claude/worktrees/agent-a9bd2e8dd954d0ada`), 6 commits on d90d0d1e, the
tree clean, **not built or tested by the coordinator**; it was in the middle of ME1's regression set when stopped.

- e8522e77 the clusters in the core (research/69 item 47): Kendon's F-formation (an o-space the group faces, the speakers'
  p-space ring, silent people in the r-space behind the gaps), primary speakers across from the player, shapes by speaker
  count, a score over candidate layouts.
- ccd0f590 the clusters on ME1, ME2 and ME3.
- a1d995d8 authored formations by rule, `worldAuthored = keep` by default, with the owner's answers above: an *audience*
  (3+ non-squad people facing one speaker or the owner within 20 degrees, within 12 m) is kept; a *rank* (3+ standing
  together facing the same way) counts only with a speaker or the owner in it. Offline over 6,453 stance records it found
  Kirrahe's speech, the council hearing and the Spectre induction, and no ordinary scene.
- 9dbd05d2 docs (research/69 item 47, research/le2-conversations-in-world.md section 18, T49, CLAUDE.md, CHANGELOG, checklist).
- 1e337fde, 2c5efc5d tuning: silent people on a pair's or triangle's ring; nobody right behind the player; an 8-degree margin.
- **Not done:** the tests and Python mirror for the owner's latest answers (its last words: "Now the tests and Python mirror
  for the owner's answers"); seated look-at and Tali's quarians facing the player are unverified as built; the regression set,
  Ashley's introduction, a 4+ speaker scene, Kirrahe untouched and ME2's Tali not yet rerun on this branch.

# To resume

The lane's work is on main (96da634d, research/69 item 48). A new lane from main with brief `coord/brief-fpc10.md` plus the
owner's answers above: write the tests for those answers, rerun the checks (the regression set, Ashley's introduction, a
scene of 4+ speakers, Kirrahe untouched, ME2's Tali), and fix what the owner's headset session finds.

# Open questions for the owner

- None outstanding on composition after 2026-11-22's answers; the headset checks are on notes/headset-checklist.md.

# Citations

- [research/69](../../../research/69-conversations-everywhere.md) items 28, 38-46; [research/le2-conversations-in-world.md](../../../research/le2-conversations-in-world.md) section 17.
- [docs/trilogy-plan.md](../../../docs/trilogy-plan.md) T49.
