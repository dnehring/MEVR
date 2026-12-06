<!-- SPDX-License-Identifier: MIT -->
# Roadmap

Where MEVR is heading, in plain terms. It has no dates: this is a one-person fan project, and priorities move with what
players report. It is updated with each release; what each release actually changed is in the [changelog](CHANGELOG.md).

Want something moved up, or found a problem? Say so in the
[MEVR thread on Discord](https://discord.com/channels/747967102895390741/1568594747591884841) ([join the server](https://discord.gg/flat2vr) first)
or open a [bug report](https://github.com/dnehring/MEVR/issues/new?template=bug.yml).

## Where each game stands

| Game | Status | What that means |
|---|---|---|
| **Mass Effect 1** | **Released** | Out of beta. Complete and the most played in a headset; it keeps getting polish. |
| **Mass Effect 2** | **Beta** | Plays much like Mass Effect 1: your hands, holsters, two-handed guns, powers by gesture, the squad, the menus. Some of it has been checked only on a simulated headset. |
| **Mass Effect 3** | **Alpha**, close to beta | The same systems are in, combat included; it becomes a beta once it has been validated in a headset. |

Two lanes run across all three games apart from those labels, because they change how scenes and machines are played
rather than whether a game is ready: [first-person conversations and scenes](#first-person-conversations-and-scenes)
and [first-person weapons and vehicles](#first-person-weapons-and-vehicles). Both stay experimental, and off by
default where they replace the game's own way, until they are solid in every game.

## Mass Effect 1: released

- **Character shadows back in both eyes.** They are off in VR since 0.3.1, because the faster stereo drew them in the
  wrong place for the right eye. The fix is to correct them for that eye, then turn them back on.
- **Standing still without swaying.** While you stand still, the game's idle animation makes Shepard's feet slide under
  you. A fix that keeps the feet planted is built and waits for a headset check before it becomes the default.
- **Performance in the heaviest scenes** (Eden Prime's fires, the Presidium), so they hold the headset's frame rate.
- **Code-signed downloads**, so Windows SmartScreen and antivirus stop warning about MEVR Setup (applied for, through
  SignPath Foundation).

## Mass Effect 2: beta

What it needs to leave beta:

- **More headset time**, above all on the parts checked only on a simulated headset so far.
- **Thermal clips reloaded by hand**, while the game still counts the ammo. The first version is off by default while
  its gesture is redesigned.
- **Hacking in your hands**, as in Mass Effect 1.
- **The Hammerhead with the Mako's controls and cockpit.** An experimental cockpit flies the Firewalker mission today.
- **3D audio and texture packs** installed by MEVR Setup, as for Mass Effect 1.

## Mass Effect 3: alpha, close to beta

What it needs to become a beta:

- **Validation in a headset:** a campaign pass through combat (the pistol to the heavy weapons, melee, powers by gesture,
  the squad), its ladders and climbs, the galaxy map and the menus.
- **Performance** measured in its heavy places, as was done for Mass Effect 2.
- **Its scripted moments that need your hands**, such as mounted guns (see
  [weapons and vehicles](#first-person-weapons-and-vehicles)).

## First-person conversations and scenes

Experimental in all three games (the VR menu's Comfort page); the 3D cinema screen stays the default. Instead of
watching a scene on a screen, you stand in it as Shepard: people walk in and gather around you, scripted walks wait for
you, and Shepard's hand actions (taking a drink) are yours to do. Most scenes already play this way; the work now is
quality:

- **The level's own light on everyone.** After a camera-framed scene, people can keep that scene's lighting when a
  conversation starts in the world. They should stand in the level's light.
- **Composition:** no face turned past you, no one lined up or standing too close, no speaker behind you.
- **The walk-in:** people arriving the way they would, and you joining a scene from where you engaged it.
- **More scenes in the world rather than on the screen**, especially Mass Effect 3's cutscenes.

## First-person weapons and vehicles

Machines and weapons the game drives with a camera of its own, played with your hands instead:

- **The Mako's cockpit** (Mass Effect 1, done): throttle, flight stick, jump jets, the turret by hand or head.
- **The Hammerhead's cockpit** (Mass Effect 2, experimental): the Mako's controls, in Mass Effect 2's missions.
- **Mounted guns** (Mass Effect 3): walk up to the gun and grip both handles to use it; your view stays at your head.
- **Climbing with your hands:** one way of climbing, vaulting and dropping for every game (Mass Effect 3's ladders
  already climb by grabbing them).
- **Your hands against the world:** the gun and your hands stop at walls and people instead of passing through.

## Later: ideas we want to build

- **Walking around your room**: Shepard following your real steps beyond the 0.75 m you can lean today.
- **The game's own scope reticles** instead of the plain duplex one.

## Needs testing in a headset

These are in the current release, but have been played in a headset only a few times or not at all. A report on any of
them helps, whether it works or not:

- Mass Effect 3 as a whole, and Mass Effect 2's parts checked only on a simulated headset.
- First-person conversations in the sequels: people's light, where they stand, and scripted walks that wait for you.
- Mass Effect 3's melee: the strike landing as you swing, with biotics on the fist or the omni-blade.
- The squad power wheel's weapons band (the right stick click).
- DLSS Super Resolution on RTX cards, and the enhanced squadmates packs.
- Thespian mode: a real microphone in a noisy room, and whether the script panel is easy to read.
- 3D audio through headphones, and the voices of people near you placed where they stand.

## Not planned

- **Aiming with your head.** You aim with your hand; the head only looks.
- **Asking you to change your VR runtime's settings** (ASW, the Oculus Debug Tool, SteamVR or Link options) to get a
  good frame rate. Fixes for that belong in the mod.
- **Anything that needs a controller's menu or system button.** Many headsets (a Quest over Link) don't give one to
  games; everything is reachable from our own menu.
- **Shipping or downloading the game's files or other modders' texture packs for you.** Those packs come from their own
  pages; only MEVR's own optional content (DLSS, the voice orders, enhanced squadmates) downloads through Setup.
- **Talking to characters in your own words.** Thespian mode takes the game's written replies, read aloud or by their
  label. Free speech would need the characters to answer things they were never written or recorded to say, with
  generated dialogue and generated voices.
- **The original (2007-2012) editions.** MEVR is built for the Legendary Edition.
