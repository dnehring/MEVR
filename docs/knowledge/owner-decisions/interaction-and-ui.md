---
type: Decisions
title: The owner's decisions - interaction, menus and controls
description: How the player reaches things (no menu buttons, our menu, the game's own screens, radials), how powers and squad orders are given, mounted guns and traversal, and the rule that new interaction designs go to the owner as options first.
tags: [decisions, owner, input, menu, powers, squad, traversal]
status: living
timestamp: 2026-12-07T02:10:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-07T02:10:00Z }
---

# How to use this page

These are the owner's decisions, not defaults a session may retune: a change that breaks one needs the owner's new word,
recorded here with its date in the landing that builds it. The first rule below governs the rest: a new gesture, body slot,
button mapping or control flow goes to the owner as options before it is built or enabled.

# Designing an interaction

- **New interaction designs go to the owner as options first; never ship a lane's choice on** (2026-11-16, the sequels'
  reload by hand: a lane had built "squeeze the left grip at a pouch on the left hip, carry the clip into the receiver", on
  by default). The owner: "putting my left hand to the hip makes no sense and I don't know why you didn't ask me about this
  earlier. So don't enable that flow." Where ME1 has no equivalent there is no default to inherit. Brief a lane to research
  and list the options (VR conventions, what the player sees) and stop; anything built ahead ships off. Check lane reports
  for "my recommendation, shipped as the default" on an interaction. The reload by hand stays off (`[Reload] enabled`,
  [weapons.md](../../systems/weapons.md)).
- **Nothing depends on a controller's menu or system button** (2026-10-25): "most users using quest 3 via link, so we can't
  assume the traditional menu buttons will be available" (PS VR2's left menu button never reached the game either). Already
  a rule in [CLAUDE.md](../../../CLAUDE.md); the consequence for design: the game's own menus open from our menu's top bar,
  and a new action goes into our menu rather than a new chord, since every button and gesture is taken
  ([input-and-movement.md](../../systems/input-and-movement.md), [main-menu.md](../../systems/main-menu.md)).

# Menus and screens

- **The player's menu is ours** (2026-10-22/23): Halcyon's ImGui menu is "opinionated, debug-heavy" and stays only as the
  developer's fallback. Decided content: it assumes first-person VR; calibration is one of its sections; colour starts from
  per-headset presets (Quest 3 over Link, OLED headsets) rather than raw sliders
  ([stereo-and-image.md](../../systems/stereo-and-image.md)); **no Squad section**; **Advanced holds Halcyon's settings
  restyled as our sub-tabs**, never a button that opens Halcyon's menu. The look is the approved glass board: dark glass, cyan
  lines, an orange accent, chamfered corners, Rajdhani and Titillium Web (`assets/menu/`). New settings UI goes into our menu,
  not into new Halcyon tabs. [main-menu.md](../../systems/main-menu.md), [research/28](../../../research/28-main-menu.md).
- **Reuse the game's screens; add VR interaction, never a copy** (2026-11-05, the omni-tool): "all of the visual states would
  exist as well ... the holographic display would likely still use the existing menu/sub-menu that's being rendered. The only
  change is that I would do a touch interaction." When a game screen is hard to use in VR, fix the interaction on the game's
  own screen first (hover, a steadier press, drag, helper buttons on our rail); propose our own UI only if that fails in the
  game, and ask. Our menu is for our settings, not the game's screens. [game-ui.md](../../systems/game-ui.md).
- **A hand-held choice is a radial at the hand, in the power wheel's look** (2026-11-05: "I thought you were going to do a
  radial menu like what we do for the power selector"). Mock up a radial first for any new selector and confirm the shape
  before building ([research/55](../../../research/55-hand-cast-powers.md) section 5).
- **Squad weapons: the left trigger is only ever the game's own weapon wheel** (2026-11-18: "just remove the custom menu and
  just always default to the classic menu"; [research/19](../../../research/19-body-holsters.md) section 13). The one
  exception the owner asked for (2026-12-03): the squad's weapons are also a band of their own on the squad power wheel
  (right stick click), beyond each squadmate's powers, its light from an omni-tool watch on the right wrist ("needs to look
  like it's coming from an omni wrist watch to have the same UX"). Do not add another weapon selector anywhere.
  [powers.md](../../systems/powers.md).
- **MEVR's own text is translated; Italian first, then Spanish, French and German** (2026-12-20, after an Italian player's
  request): gettext catalogs loaded by our own small loader, the menu following the game's language by default. Russian,
  Polish (languages the game itself ships) and Mandarin wait for the owner's yes. [localization.md](../../systems/localization.md).

# Powers and the squad

- **Every power can be cast with the left hand alone while the right holds a gun** (2026-11-05: "we need to allow some casts
  to use just the left hand if they are using a weapon"). Two-handed casts are only ever an extra for free hands. Effects
  tied to the casting hand (the bolt, a charge glow) belong on the left hand; the right arm stays on the gun. When designing
  or changing a cast gesture or power visual, check the weapon-drawn case first; add no condition that needs an empty right
  hand. [powers.md](../../systems/powers.md).
- **One gesture per power; the arm shows which** (2026-12-20, after ME3's Prologue left five of nine gestures casting nothing with
  four powers: "We're keeping the one gesture per power, and find a non intrusive visual to map the gesture to the power icon on
  the arm"). A gesture with no power stays unassigned: no fallback to the nearest power, no fewer gestures with a small roster.
  Each badge on the arm carries a faint mark of its gesture (`[PowerWheel] armGestureMarks`, on). Still arrows pointing the
  motion's way in the room were "somewhat confusing" (2026-12-21); the owner chose an animated trace (a head moving the way the
  hand moves, ring for an open hand, dot for a fist) over fixed legend glyphs, hand pictograms or chevrons laid on the arm;
  [powers.md](../../systems/powers.md) "The gestures' marks".
  The badges themselves show the game's own icon of the power, as the wheel does ("I would think they would correspond to the
  actual biotic power from the power wheel", 2026-12-21; ME3's until then were ours or a generic hexagon). Whether the trace
  teaches the motion is open: the owner was "not sure" of it; judge it again with the real icons on.
- **Squad control has three inputs: placement's arc, the squad power wheel and voice** (2026-11-04: orders without a
  microphone, voice an addition; 2026-11-18: the left-grip gesture orders removed on every game after ME2's squad walked off on
  stray squeezes, "since we have our dedicated system of squad control I don't see why we'd want to support any other
  method"; 2026-12-01: the squad's powers on a wheel of their own at the right hand, on the right stick click in place of the
  game's power wheel). Placement is Y and the left hand since 2026-11-29 (`game/SquadPlace`). No other squad-order input
  without the owner's yes, and **a removed method is never kept behind a setting "just in case"**. Every order ends in the one
  game-thread dispatcher, `game/SquadOrders` (`Give`, `GiveAt`, `GivePower`). [squad.md](../../systems/squad.md) (its "B arc"
  wording predates the swap to Y), [powers.md](../../systems/powers.md), [research/54](../../../research/54-voice-squad-commands.md).

# Holding a gun

- **With both hands on a gun the barrel points along the line between the two controllers** (2026-12-24, asked with the
  alternative of keeping the gun's angle from the grab: "Line between controllers"), the same on every grab (2026-12-11), the
  drawn left hand on the gun's foregrip; a calibrated hold keeps the player's own calibrated relation to that line.
  [weapons.md "Two hands on the gun"](../../systems/weapons.md), [research/133](../../../research/133-two-hand-gun-flip.md).

# Objects in the world

- **Use Mako-style seated controls in the Hammerhead and limit Skycar steering to 90° each way** (November 2026). The
  owner pointed to Mako V1's seated VRIK and its reuse for the Skycar. Use the seated IK on the tracked driver and align
  the hands with the physical HOTAS grips. In the Skycar the grips rotate around the fixed hub with steering input.
  The owner asked for chase-camera defaults on 2026-11-28 while the Hammerhead's manual test was pending, with the Mako
  explicitly excluded. Confirm driver clearance and full-lock reach in the headset. [T35 vehicle scope](../../trilogy-plan.md#t35-vehicles-the-mako-the-hammerhead-the-atlas-g44),
  [Skycar chase research](../../le2-skycar-research.md).
- **The Hammerhead's live display zooms as the Mako V2 does** (2026-12-16, the owner chose "Mako V2 style zoom" over an
  always-on picture or a rear view): driving stays see-through, the right stick's click steps a magnified gun-camera picture
  along the cannon's aim over the windshield (30, 12, 5 degrees, off) with a reticle over its centre, then back. On
  2026-12-21 the owner asked for more height and the Mako V2 cockpit's digital look, "to make it look more obvious that this
  isn't a real display", and chose: the screen past the glass over the roof's edge and the dash, the V2's blue film,
  scanlines, and a frame with a readout (not an edge vignette and grain). The same day, for the blend the Mako had between its
  interior and the digital view ("it felt like an extension") and for the teammates who will sit in front, the owner chose:
  the cabin in front (only the bare shell behind the picture; the overhead display, the controls, the body and anyone seated
  ahead drawn over it), the screen's light spilling onto the cabin and fading with the zoom, and a bezel with a header strip
  round it (not soft, feathered edges).
  [mako.md "The Hammerhead's gun-camera zoom"](../../systems/mako.md#the-hammerheads-gun-camera-zoom).
- **ME3's mounted guns are grabbed, not entered** (2026-11-25): the player walks up to an unmanned gun (A never walks Shepard
  to it), closes both hands on its grips, the hands drawn closed on them as on the Mako's controls, and uses it at once; the
  view stays at the player's head; the tracked body never leaves (no driver pose, no enter or exit animation); letting go of
  both grips shuts it down with one thump. The rifle hidden while manned is fine. Moving shuttle scenes keep the player:
  letting go only idles the gun, and the level ends the ride (`gg::KeepsPlayer`, `src/core/vr/GunGrips.hpp`). The owner found
  a seated mode "too bespoke". Other details (fire hand, reload, left trigger) go to the owner as options.
  [research/le3-mounted-guns.md](../../../research/le3-mounted-guns.md) sections 12-15, [trilogy-plan.md](../../trilogy-plan.md) T35.
- **ME3's Atlas wears the player's arms** (2026-12-22, after Titanfall 2: "the arms are emulating our movement"; the owner chose
  it "with the left-hand swing to validate"): the cannon follows the right hand and shoots where it points, our ring on the
  target; the claw follows the left hand and a real swing is the game's melee, B still too; the reach is scaled to the
  machine's with a slight lag for its weight; walking and turning stay on the sticks.
  [mako.md "ME3's Atlas"](../../systems/mako.md#me3s-atlas), [research/135](../../../research/135-me3-mission-saves.md) section 4.
- **Rannoch's Reaper is a little easier in VR** (2026-12-23: "make sure that works (and probably make it a little easier for VR
  for difficulty)"): the hand aims the targeting laser. How much easier was ours to pick, the headset still to judge it: the
  target 1.5 times as wide, the Reaper's beam turning at 0.7 of its rate, at every difficulty; `[TargetLaser] easier = 0` is the
  flat game's. [weapons.md "ME3's targeting laser"](../../systems/weapons.md#me3s-targeting-laser-rannochs-reaper),
  [research/136](../../../research/136-me3-reaper-laser.md).
- **One traversal system for ladders, the vault, ME1's mount and fall and ME3's gap jumps** (2026-11-21: "ensure that we
  maintain the build once/reuse"; ladders: "grip the ladder and then it would do the fade transition. It just needs to feel
  natural"). The owner approved all of research/81's recommendations: grip, then a dip to the other end
  (`[Traversal] climb = dip | paced | ride | use`), the gun holstered, hand over hand only as an option. From the landing a
  grip counts on the ladder's head and its rails 1.0 m above it (2026-11-27, "Both"). After the headset (2026-12-03): a grip
  anywhere on the ladder's face counts, hand contact on the rails only, the cue "Grip ladder"; **never key a grab to guessed
  rung positions**. [research/81](../../../research/81-traversal-system.md) sections 8.8-8.9,
  [the traversal work stream](../workstreams/traversal.md), [input-and-movement.md](../../systems/input-and-movement.md).

# Parked

- **Left-hand mode is not for release and has the lowest priority** (2026-11-06: it "will likely not make the main release,
  so make sure this doesn't get priority over any other process"). Stages 1-2 (`[Controls] dominantHand`) live only on the
  unmerged branch `left-hand-mode`, never run in the game. Don't merge, deploy or claim the game for it while other work needs
  the machine; resume only when the machine is idle, rebased onto main. On resume: the branch's research note is numbered 61,
  which main has since used for another note, so it needs a new number; the omni-tool rail's side (`[OmniTool] railSide`)
  should follow the gun hand. Listed in [the coordinator's page](../workstreams/paused/coordinator-lanes.md).

# Citations

- Memories (the owner's notes, kept by the sessions): ask-before-interaction-designs, no-menu-buttons, own-vr-menu,
  reuse-game-screens, radial-selectors, left-hand-casts-with-weapon, squad-orders-flat-first,
  mounted-guns-physical-first-person, one-traversal-system, left-hand-mode-branch.
- [research/19](../../../research/19-body-holsters.md), [research/28](../../../research/28-main-menu.md),
  [research/54](../../../research/54-voice-squad-commands.md), [research/55](../../../research/55-hand-cast-powers.md),
  [research/81](../../../research/81-traversal-system.md), [research/le3-mounted-guns.md](../../../research/le3-mounted-guns.md).
