---
type: Decisions
title: The owner's decisions - the first-person body and scenes
description: The rule that Shepard's authored animation never plays on the body the player sees, scripted hand actions performed by the player, how scenes are staged and cut, who owns their tuning, and the parked romance ride.
tags: [decisions, owner, first-person, body, scenes, conversations]
status: living
timestamp: 2026-12-07T02:10:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-07T02:10:00Z }
---

# How to use this page

These are the owner's decisions, not defaults a session may retune: a change that breaks one needs the owner's new word,
recorded here with its date in the landing that builds it. Conversations and scenes have their own, fuller page,
[the first-person dialogue rules](../first-person-dialogue/owner-rules.md); this page holds the body-wide rules and points
there for the rest.

# The body

- **In first person, Shepard's authored animation never plays on the body the player sees** (2026-11-20, first of the scene
  actions: "it will be strange to ever have Shepard's animation ever take place. This is a rule"; then "my rule about playing
  Shepard animations while in first person is a general rule"). Every first-person system (scene actions, moments, seats,
  conversations, actions on foot) replaces his authored motion with the player's tracked body; where the game depends on an
  animation (notifies, root motion, props at keys, waits) keep its logic, not its motion. Stated in
  [CLAUDE.md](../../../CLAUDE.md); the audit and plan are [research/76](../../../research/76-no-authored-shepard.md)
  (trilogy-plan T55, [the work stream](../workstreams/no-authored-shepard.md)). The owner answered its questions and the
  lanes' follow-ups with "All recommendations" (2026-11-21, research/76 sections 6.1 and 6.2), among them:
  - a hand gesture a scene needs becomes a scene action; a still pose held under the player's tracking is the player's body
    (the base pose, `[Body] basePose = 1` by default);
  - the walking legs keep the game's cycle (`[Body] baseMovingLegs = animation`) until the owner compares `steps` in the headset;
  - a seat is a place: one move down under a dip, a still seated lower body; with no chair under him he sits where he stands
    (since 2026-12-01 only within 1.5 m of the scene's place: the first-person dialogue rules, "A seat or crouch belongs to the
    scene's place");
  - the base body runs through ME2's vault and ME3's ladders; ME3's roll from A is refused on foot; heavy melee stays opt-in;
  - scenes where someone acts on Shepard go to the 3D screen by census kind, a conversation with one acted-on line whole; on
    foot a knockdown hides the body below the shoulders under a dip. Flinches are not knockdowns, and since 2026-11-26 (with
    staggers on ME2 and ME3 since 2026-12-01) they are refused for the player in first person (research/92);
  - no tracked controllers: the arms hang at the sides.
- **Scripted hand actions are the player's own, through one core that scales by kind** (2026-11-20, ME3's bar drink: "We see
  it physically in front of us. We pick it up ourselves through the model. There's no animation. We pull the drink up to our
  lips, all in VR"; "This will be a part of a core rule set ... build an interaction system to allow this to scale"). The
  census found about 720 such scenes across the trilogy, so a new kind is a gesture plus generated table rows, never a scene
  script. Approved the same night: after the put-down, the timeout (20 s) or B, the scene ends at once with the game's own
  outputs; an offered prop is placed within reach on its surface, not in the air. Gesture thresholds and timeouts are starting
  values awaiting the owner's yes. [research/75](../../../research/75-scene-actions.md),
  [research/74](../../../research/74-hands-census.md), [the work stream](../workstreams/scene-actions.md), trilogy-plan T54.
  (An earlier choice that day, the drink played as Shepard's authored arms brought to the player's eyes, is superseded by the
  rule above.)

# Scenes

- **Staging, cuts and dips** (the owner's headset notes of 2026-11-09 to 2026-12-01: no pivoting, a conversational circle
  people walk into, the player never moved or frozen by the game except while the wheel is up, no dip within one space, an
  authored formation never changed): all in [the first-person dialogue rules](../first-person-dialogue/owner-rules.md), with
  the mechanism names. Decide by rule from the game's data, never by hand per scene.
- **One session owns the tuning of first-person dialogue on the three games** (since 2026-12-01): route changes to it rather
  than editing `game/ConversationWorld`, `game/SequelConversationWorld` or their core in parallel.
  [First-person dialogue - start here](../first-person-dialogue/start-here.md) "Who owns it". Since 2026-12-03 it also builds
  realistic walk-ins (people walk to where the scene sends them, never step on the spot; the owner: "immersion is key").
- **The romance ride is parked research: off, unoffered, not ported** (2026-12-03, after the first ride on ME1: "this would
  probably take too much curation to be able to get a good, reliable experience"). `[Cinematics] romanceRide` stays off by
  default and in no menu; don't port it to ME2 or ME3, propose tuning or plan runs for it until the owner asks. Romance
  conversations stay first person until the acted-on line, then the 3D screen.
  [conversations-world.md](../../systems/conversations-world.md) "The romance ride".

- **Use shared scene decisions** (2026-12-12). The owner asked for "a holistic solution and avoiding one off rules",
  like a decision tree or random forest. Decide from observable scene facts and test the same policy against different
  conversations. The owner approved a development console command for on-foot plot setup so the runner can exercise
  natural starts while the existing rule for conversations already running at load stays intact.

# Citations

- 2026-12-12. The owner agreed to the [trilogy plan](../../first-person-director-plan.md) and asked to
  "first create Comprehensive plan and then execute it". Start with live attention and placement,
  then use the ME3 opening to test the systems together. New player controls still need a decision.

- Memories (the owner's notes, kept by the sessions): no-authored-shepard-in-first-person, scene-actions-player-performed,
  first-person-scene-staging, no-dip-within-one-space, dialogue-tuning-owner, romance-ride-parked,
  fp-conversations-sequels-in-release.
- [research/74](../../../research/74-hands-census.md), [research/75](../../../research/75-scene-actions.md),
  [research/76](../../../research/76-no-authored-shepard.md), [trilogy-plan.md](../../trilogy-plan.md) T54, T55.
