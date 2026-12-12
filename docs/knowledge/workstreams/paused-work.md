---
type: Report
title: Paused work - where everything stands
description: The living start page for resuming any paused work - one row per work stream (the coordinator's lanes and every session's own work) with its state, what is open first and its hand-over page; written 2026-11-30 while the owner validates the game, updated in every landing that moves a stream.
tags: [status, paused-work, coordination, resume]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# Why this page

The owner, 2026-11-30: "comprehensive documentation on the work that's currently hanging so that we don't ever lose context if we
start it back up again ... commit the living document into the code base so that it is easy to start up this work again after
we've validated the game."

Every session that worked on the mod in the week before wrote its own hand-over page ([paused/](paused/index.md)): goal, state
(commits), what was verified, what is not, numbered steps to resume, and the questions waiting on the owner. This page is the
table of them. **Keep it living:** a session that resumes a stream updates its page and its row here in the same landing; a
stream that is finished and checked in the headset leaves the table (its page stays as history).

# The state on 2026-11-30

- **Nothing is half-built.** Every stream's commits are on main (913f6d02), and that build (0.5.0+913f6d024e) is installed on
  ME1, ME2 and ME3. No lane, game run or build is running; no worktree holds unlanded work of these streams.
- **What hangs is verification and decisions:** most of this work has been checked by tests and on the fake headset only. The
  owner's validation in the headset comes first; its findings decide the order below.
- Unlanded branches from older work (biotics WIP, left-hand mode, parked backdrop art, WIP docs) and the stale branches safe to
  delete are listed in [the coordinator's page](paused/coordinator-lanes.md#branches-not-on-main).

# The streams

| stream | state | open first | page |
|---|---|---|---|
| Conversations and scenes in first person (coordinator lanes: continuity, stage once, census, walk, held height) | landed, installed; tuning owned by one session 2026-12-01 to 12-12, handed over to the next agent with nothing in flight (start page "Resume here") | the owed list in open issues (the debriefing save and the decision pack wait on the owner; the talk-walk A/B, ME3's prologue, reach at scale); ME3's walk lifts Shepard onto furniture; seated held views on the sequels never reached | [first-person-dialogue](../first-person-dialogue/start-here.md) (start page, open issues), [coordinator-lanes](paused/coordinator-lanes.md) |
| ME2 conversations: the black box, per-shot lighting, Jacob's turn-away | landed | the black-box fix not seen in the headset; the lighting cause inferred, not seen | [me2-convo-black-box-and-lighting](paused/me2-convo-black-box-and-lighting.md) |
| ME2 intro: Thespian lines, Shepard's body in held moments | landed | Thespian on ME2 and the Joker scene not run in the game | [me2-intro-thespian-and-body-in-moments](paused/me2-intro-thespian-and-body-in-moments.md) |
| Seats like the Mako (ME1's game seats, Chora's Den) | landed | the dancer's seat unreachable by script | [seats-like-the-mako](paused/seats-like-the-mako.md) |
| ME2's eye-different culling (black boxes through doorways) | fixed on the fake headset (6c666abc: the lights' scissor rects, `scissorToEye`), installed for ME2 | the owner's headset check on ME2 and ME3 (ME3 reproduced and fixed on the fake headset, Shepard's cabin); ME2's title flicker not looked at | [me2-eye-different-culling](paused/me2-eye-different-culling.md) |
| Bug reports from the menu, the report relay, shadows at their source | landed, installed | the ME1 shadows hook has never run in the game | [bug-reports-relay-shadows](paused/bug-reports-relay-shadows.md) |
| ME2 tutorial gates, the reload, B/Y and the power wheel, vague voice orders | landed, installed | none of it run in the game; ME3 untried; the left trigger reaching the sequels as LB | [vr-tutorial-gates-and-controls](paused/vr-tutorial-gates-and-controls.md) |
| ME2 heavy weapon (the grenade launcher) | landed | the flip, the front grip, the barrel, the let-go and the two-handed back grab (2026-12-03) not seen in the game | [me2-heavy-weapon-grenade-launcher](paused/me2-heavy-weapon-grenade-launcher.md) |
| Holster quick grabs, the cast lockout, the gun toss removed, Ghidra sharing | landed | nothing tried in the headset (quick grabs, the buffer, the cast lockout) | [holster-quick-grabs-and-ghidra-sharing](paused/holster-quick-grabs-and-ghidra-sharing.md) |
| Biotic gestures and their haptics; Virtual Desktop's haptics probe | landed | the owner's ME2 Vanguard punch retest; whether the nine feels can be told apart | [biotic-gestures-and-haptics](paused/biotic-gestures-and-haptics.md) |
| Hand collision (research/104, T62) | landed in steps | the headset verdict; ME1 and ME3 never run; step 4 (the conforming hand) not built | [hand-collision](paused/hand-collision.md) |
| One traversal system (T57): ME3 ladders, ME1 mount and fall | finished on main (the face grip fixed 2026-12-03) | the game and the headset | [traversal-t57-ladders](paused/traversal-t57-ladders.md) |
| Thespian mode: misheard names, the menu switch | landed | the owner's voice in the headset; the menu fix not seen in the game | [thespian-names-and-menu-toggle](paused/thespian-names-and-menu-toggle.md) |
| Release, and the Nexus / ME3Tweaks Mod Manager route | 0.4.1 superseded by 0.5.0; the route researched | the Mod Manager route not built (the ASI still needs Setup's files) | [release-and-mod-manager-route](paused/release-and-mod-manager-route.md) |

# How to resume after the owner's validation

1. Collect the owner's findings: `tools/mevr-reports.ps1 -New` (Report a bug from the headset saves the last 30 s) and
   `notes/headset-checklist.md`; sort each finding to its stream above.
2. `powershell -NoProfile -File tools\mevr-status.ps1 -Has <main>` (the machine, the installed build, the run lock).
3. Read the stream's page and its "To resume" steps; brief a lane with the skill `agent-workflow` (section 7). At most two lanes,
   one game run at a time ([How lanes are run and landed](how-we-run-lanes.md)).
4. Land as the lanes do (both trees `-Test`, `tools/land-on-main.py`), and update the stream's page and its row here in the
   same commit.

# Citations

- [How lanes are run and landed](how-we-run-lanes.md); [Status on 2026-11-22](status-2026-11-22.md) (the previous stop);
  docs/trilogy-plan.md (the work list by feature); docs/trilogy-parity-ledger.md (each system's state per game);
  notes/headset-checklist.md.
