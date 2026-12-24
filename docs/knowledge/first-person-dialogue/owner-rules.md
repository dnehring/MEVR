---
type: Decisions
title: First-person dialogue - the owner's binding rules
description: Every rule the owner has set for first-person conversations and scenes, by topic, with the date and the owner's words where they were recorded - the constraints any tuning must keep.
tags: [conversations, first-person, decisions, owner]
status: living
timestamp: 2026-12-01T18:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-01T18:30:00Z }
---

# How to use this page

These are decisions, not defaults: a change that breaks one needs the owner's new word, recorded here with its date. A new
rule the owner gives goes here in the landing that builds it. Where a rule came with a mechanism, the mechanism's name is
given so it can be found in [Architecture](architecture.md) and [Settings](settings.md).

# Scope

- **Release scope on ME2 and ME3** (2026-11-19: "We need to bring the first person dialogue option into me2 and me3 ... I'm
  changing priorities to make them a part of release"). **Experimental, off by default** on all three games; the 3D cinema
  screen stays the default. On-by-default was never answered: it stays off.
- **One unified system for the three games** (2026-11-19, 2026-11-16 "unify the approaches"): ME1's rules and defaults on
  the sequels; deviate only where the game forces it. Fixing ME1's core where ME1 has bugs is allowed ("I'm not opposed").

# The player

- **Never moved or frozen by the game** (2026-11-10/11): the player keeps the place where they engaged the conversation. The
  automatic guided walk to Shepard's mark was rejected outright ("a terrible experience"). "I should never be forced to be
  stationary", except below.
- **The wheel up holds the stick** (2026-11-28: "When wheel is up we'll maintain not being able to walk"); walking with the
  wheel up was built behind a switch and rejected. The stick that picked walks only once let go.
- **Walking with the wheel down** (2026-11-28, all three games since lane ME1CONT): up to 1.4 m/s inside 4 m of the circle;
  held while seated, in the game's black or fade and 1.5 s after, on a moving lift or ride, and while a scene action has the
  hands; steps stop at walls, closed doors, ledges, people and the triggers the level's script listens to. Slower walking in
  conversations is welcome. Mechanism: `cw::DecideWalk`, `core/vr/WalkGuard`.
- **Height in scenes matches the height on foot** (2026-11-29, the council-hearing jump), except seated or a view apart
  (lane HEIGHT1).
- **Start position** (2026-11-28): the sequels start where the drawn scene has Shepard (`worldStartPlace = scene`), research/96
  section 3.5.
- **The player's own body and arms never vanish** during a scene (2026-11-10).
- **A seat or crouch belongs to the scene's place** (2026-12-01, Jacob's meeting on Lazarus, crouched behind cover beside him: "I
  would expect to just see a fade to black transition so that we can be placed exactly where Jacob needs us to be placed for that
  type of a scene"). When the scene seats or crouches Shepard and its place for him is past "where he stands" (1.5 m) from the
  player, the seat's dip takes the player there; nearer, he sits where he stands (the 2026-11-21 rule, now for the near seat
  only). Mechanism: `cw::SeatAtScenePlace`, `[Cinematics] worldSeatAtMark`.

# Shepard's body

- **Shepard's authored animation never plays on the body the player sees** (2026-11-20, a general rule: "it will be strange
  to ever have Shepard's animation ever take place. This is a rule"). Where the game depends on an animation, keep its logic,
  not its motion. research/76, trilogy-plan T55.
- **Scripted hand actions are the player's** (2026-11-20, Purgatory's drink): the player picks up the prop and does it; one
  scalable core, never a per-scene script (research/75, T54).

# The people

- **No pivoting** (2026-11-10): people do not turn on the spot to face each speaker ("it also looks pretty unnatural");
  composition first, the game's own look-at chain second, nothing third. Attention by each person's part in the line
  (`worldTurn = roles`).
- **The game's authored animation of the others is kept** (2026-11-11): head nods, arm gestures; nothing of ours may flatten
  or replace them.
- **A conversational circle that people walk into** (2026-11-11): silent people stay put; whoever speaks or is spoken to
  walks slowly into a circle with the player, with the game's own AI; the circle re-gathers when the player moves. "Each
  scene is different": per-scene behaviour by rule from the game's data, never by hand per scene.
- **Never a line** (2026-11-22): mostly stationary speakers form a triangle, square or ring where everyone sees everyone;
  clusters round the primary speakers ("if there's 5 speakers they could do like 3 x 2, the focus is speaker visibility and
  naturalism"). The shape is for the speaking characters.
- **An authored formation is never changed "in any capacity"** (2026-11-22, Kirrahe's speech): nobody in it is movable, the
  squad included (`worldAuthoredHold`). An audience the scene faces at a speaker is kept; a group the scene points at Shepard
  faces the player (Tali's quarians: "I'm the threat"); seated people keep their seats.
- **A person holding the director's pose is not turned toward the player** (2026-12-11, Thane and Samara: "a lot of these are from
  the director"): someone the circle can't walk (seated, a stunt actor with no AI, off the ground, on a matinee's track) keeps the
  pose the scene gave them, and their head turns only as far as it reaches from it. A look at the player is owed to them only
  within a glance of their body's facing, as a bystander's: standing outside their front is the player's choice of place, never
  face-off-you (`scene_audit.holds_pose`, `cw::LookOwedToPlayer`'s `bodyHeld`).
- **Continuity: no drawn pops** (2026-11-29, Jacob on Lazarus: "characters would almost have discrete animation frames";
  "Ideally I want a robust fix"): a robust layer, not a closeness rule. Yes the same day to dropping the camera's cheats and to
  carrying real re-stages out of the player's sight (lane POSE1).
- **Stage once** (2026-11-30: "always prefer the prior movements to make the movements more fluid ... remove jumps if it means
  they end up in a similar location"): one place per person per conversation (lane STAGE1). "We can try the new walking
  rule" on ME1 the same day (lane ME1CONT).
- **People leaving** (2026-11-19, Udina popping out): the script's hide or removal is held while the player can see them; they
  walk away with the game's AI out of sight, then the game's change is applied; a short dip only as a fallback (`worldExit`).

# Cuts, dips and the screen

- **A fall is lived in first person** (his reports of 2026-12-20 and -22 on ME3's Earth: "actually should have been first person
  experience", "suspended where I'm supposed to have ... dropped down"): where the script puts Shepard somewhere nobody can walk to,
  the view goes with him under a dip and the scene stays off the 3D screen (`worldReachJoins`, 2026-12-24).
- **No dip within one space** (2026-11-09): dip only when the composition is completely different (another area, a time
  skip, a different cast, a place nobody can walk to); a teleport inside the same space is where the player is wanted, not a
  cut. Decided by rule (`cw::DecideOpening`), never per scene.
- **A blink in the middle of the player's own walk with nothing changing is wrong**; one that covers a real change is fine
  (2026-11-10).
- **Scenes with no place for the player go to the 3D screen** from a generated, presence-based table (2026-11-19). Remote
  shots on the 3D screen (yes, lane FPC10). ME2's level cutscenes that walk Shepard: "as many as possible to help with
  immersion" in first person.

# Process

- **Get a yes before any new player-facing default**; present interaction designs as options (2026-11-10/11, 2026-11-16).
- **Measurements over the owner's eye**; reproduce at the place and judge by numbers or an image oracle, then one headset
  confirmation (2026-11-30).
- **Sampled runs, not sweeps** (2026-11-09/10).
- **Tests move with the left stick as a player would**, never an automatic walk (2026-11-11).

# Citations

- Memories (the owner's notes, kept by the sessions): first-person-scene-staging, no-dip-within-one-space,
  fp-conversations-sequels-in-release, no-authored-shepard-in-first-person, scene-actions-player-performed,
  ask-before-interaction-designs, judge-by-snapshots-not-owner, sampled-runs-not-full-sweeps.
- research/59, research/69 (items 46-50), research/96 section 3.5, research/97 section 5.6,
  research/le2-conversations-in-world.md sections 21-22, research/76, research/conversation-exits.md.
- [First-person conversations: composition](../workstreams/first-person-conversations.md) (the 2026-11-22 formation rules
  in full).
