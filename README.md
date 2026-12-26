<!-- SPDX-License-Identifier: MIT -->
<!-- Hero banner: a still of the landing page's own 3D scene (site/bay.js), so no game art. The older draft built on EA's
     official screenshot stays out until its use is cleared (EA's fan-content rules). -->
<p align="center"><a href="https://dnehring.github.io/MEVR/"><img src="assets/readme/hero.jpg" alt="MEVR: Mass Effect in VR. Cargo crates lifted by biotics in a hangar"></a></p>

# MEVR: Mass Effect in VR

**Play the Mass Effect Legendary Edition trilogy in virtual reality, with your own hands.** MEVR is a free, open-source
mod that puts you inside Shepard: stereo 3D at life size, head tracking, and motion controllers for everything. Draw your
pistol from your hip, steady a rifle with both hands, throw grenades from your chest, cast biotics and tech powers with
a gesture of your left hand, send your squad with an arc or by voice, and drive the Mako from its cockpit.

**[Download MEVR-Setup](https://github.com/dnehring/MEVR/releases/latest)** ·
[Website](https://dnehring.github.io/MEVR/) · [Controls](docs/controls.md) · [Roadmap](ROADMAP.md) ·
[Changelog](CHANGELOG.md) · [Report a problem](#report-a-problem) · [Discord](https://discord.gg/Djg98GERV9)

Also listed on [UnflatVR](https://unflatvr.com/game/pcvr/mevr-dnehring/), a directory of VR mods for flat games.

> **Where each game stands.** **Mass Effect 1: released**, the most complete and the most played in a headset. **Mass Effect 2:
> beta**, playing much like Mass Effect 1 with less headset time. **Mass Effect 3: alpha**, close to beta once it has
> been validated. First-person conversations are experimental in every game. Your reports are very welcome; what comes
> next, and what needs testing, is in the [roadmap](ROADMAP.md).

<!-- Screenshot: holding a pistol, hand reticle and wrist status visible -->
<!-- Screenshot: the power wheel at the left palm -->
<!-- Screenshot: the Mako cockpit with throttle and stick -->

## Get started

1. **Download** `MEVR-<version>.zip` from the [Releases page](https://github.com/dnehring/MEVR/releases/latest) and
   unzip it anywhere. Keep the `payload` folder next to `MEVR-Setup.exe`.
2. **Start the game once and quit**, so it creates its settings file.
3. **Run `MEVR-Setup.exe`, pick the game at the top (Mass Effect 1, 2 or 3) and click Install.** It finds your game
   (Steam, the EA app, or a folder you pick), installs the mod and its own loader (no ME3Tweaks Mod Manager needed), and
   sets the game up for VR. Everything it changes is recorded, so Uninstall puts your game and settings back exactly.
4. **Click Launch.** It starts SteamVR when that's your runtime, then the game straight past the Legendary Edition
   launcher. Put on the headset.

**Updates:** MEVR Setup checks for a new release each time it opens (since 0.5.1) and offers **Download and install**;
the VR menu also tells you when one is out. Setup verifies the download, waits for the game to close, and keeps your
game settings, VR profiles and calibration. From 0.5.0 or older, open **Welcome > Updates > Check** once.

In the game, **hold both stick clicks** (or press `\`) for the VR menu: comfort, controls, calibration, display and
more. The first start offers a one-minute **calibration** that measures your height, arms and aim: worth doing.

Windows SmartScreen or an antivirus may warn about the setup, because releases aren't code-signed yet
([code signing policy](docs/code-signing.md)): choose **More info > Run anyway**.

### Optional content (in MEVR Setup)

- **DLSS Super Resolution** on a GeForce RTX card: select it under **What goes in** before **Install**. Setup downloads
  the DLSS component (its own release) once, installs it beside the mod and keeps it for Repair.
- **Voice orders** (all three games): Setup downloads the speech recognizer and its models into the game's folder.
- **Enhanced squadmates** (experimental): optional squadmate texture packs, downloaded per game
  ([how it works](docs/character-textures.md)).
- **Texture packs** (Mass Effect 1): Setup points you at each pack's own page and installs what you download.

## What you need

- **Mass Effect Legendary Edition** on PC (Steam or the EA app), game version **2.0.0.48602** (the current one). On
  any other version the mod switches itself off and leaves the game untouched.
- **A PC VR headset** through OpenXR (SteamVR, the Meta app or Virtual Desktop):
  - **PS VR2** with Sony's PC adapter, through SteamVR: the headset most testing used.
  - **Meta Quest** through Steam Link (tried), or Quest Link / Air Link on Meta's runtime (expected to work; only an
    early build was tried there).
  - **Others** (Index, Vive, Reverb G2, Windows Mixed Reality): their controllers are supported, but they haven't been
    tried yet. [Which controllers can do what](docs/controls.md#headsets-and-controllers).
- **A strong GPU.** Development runs on an RTX 4090; the heaviest scenes don't hold 90 Hz everywhere. The Display
  page's Performance setting (Quality, Balanced, Performance) trades detail for frame rate, and DLSS Super Resolution
  helps on RTX cards.
- Start your headset's runtime and wake the headset before the game: the game connects to VR once, at its start.

## Features

All three games unless marked.

**Your hands**
- You aim with the controller, never your head; your arms, hands and fingers follow the controllers, the gun is in
  your hand (either hand), and it kicks when you fire.
- Body holsters: pistol at the right hip, shotgun at the left, rifles over your shoulders. Reach and squeeze to draw;
  let go at the holster to put it away. Only holsters draw.
- Hold rifles with both hands; red dots and holo sights on the guns, and a real zoomed scope on the sniper rifle.
- Physical grenades from your chest, melee by a real strike (Mass Effect 3: it lands as you swing, with biotics on the
  fist or an omni-blade), and vent an overheated gun by racking it (Mass Effect 1).
- Climb by hand: Mass Effect 3's ladders by grabbing them; vault low walls with a double A (Mass Effect 2 and 3).

**Powers**
- Your powers on a wheel at your left palm, lit from the omni-tool; lock on an enemy with your left arm and push your
  open hand to cast. Powers on yourself by a gesture (palm on your chest, slapped onto the gun).
- **Biotics and tech by gesture:** equip the wheel's Biotics or Tech tile and cast with motions of your left hand:
  lift, throw, pull, slam, and a second set with a fist. Biotics leave your hand, curve round cover and show on your
  armoured forearm.
- **"I am a biotic god" mode** (off by default): faster biotic recharge, pistols and shotguns that shoot where you
  point, a stronger Barrier.

**Your squad**
- Hold **B** and an arc leaves your hand: let go and they hold where it lands. Double-tap B to call everyone back.
- **Right stick click:** your squad's powers on a wheel at your right hand, and since 0.5.1 their weapons in a band
  beyond. The **left trigger** opens the game's own weapon wheel at your left hand.
- **Voice orders:** hold your hand to your ear like a radio and speak the order.
- **Thespian mode** (experimental): speak Shepard's lines yourself and the game takes the reply you read.

**The world**
- Life-size stereo, rendered from where each eye really is; crouch for real, take cover by ducking behind things.
- Conversations and cutscenes on a large 3D cinema screen at your headset's full frame rate. **First-person
  conversations** (experimental, the VR menu's Comfort page) stage them around you instead: people gather into a
  circle, walk in, and scripted walks wait for you.
- The game's screens (shop, loot, squad, journal, codex, map) as panels in the room, worked by laser pointer or
  fingertip. Tap your left wrist for an omni-tool menu of them.
- The galaxy map as a hologram over the Normandy's projector.
- The HUD on a panel that follows your body, your health and shields on your left wrist, your gun's heat or ammo on
  the gun.
- 3D audio for headphones (Mass Effect 1): sounds placed where they happen, voices where people stand.
- A **streamer desktop** (Display page): a steady 16:9 view of what you see, for OBS or any recorder.

**The Mako**
- Sit in its cockpit with a throttle lever and a flight stick; tilt to steer, twist to turn on the spot, and steer
  the jump jets in the air. A squadmate runs the guns while you drive, or take them with your right hand.
- Repair it from the desk button, call extraction with the overhead handle; the cockpit flashes red when it's hurt.
- Mass Effect 2's Hammerhead has an experimental first-person cockpit in the Firewalker mission (off by default).

**Comfort and setup**
- Smooth or snap turning, an optional vignette, walking toward your head or your left hand, per-headset colour
  presets, FSR upscaling or DLSS Super Resolution.
- Our own VR menu, which pauses the game, with the game's pause menu one click away.
- One-click install for each game, Repair (after Steam's "verify files"), exact Uninstall, and the optional content
  above.

What each release changed is in the [changelog](CHANGELOG.md); every button and gesture is in [Controls](docs/controls.md).

## Known issues

- **Mass Effect 2 is a beta and Mass Effect 3 an alpha**: much less played than Mass Effect 1, some of it checked only
  on a simulated headset (Mass Effect 3 the least). Not there yet: hacking in your hands, reloading thermal clips by hand (off by default while the gesture is
  redesigned), 3D audio and texture packs for the sequels, the Hammerhead's controls outside its experimental cockpit.
- **Performance:** the heaviest scenes don't hold 90 frames a second everywhere; a lower Performance mode or DLSS helps.
- **Walking more than about 0.75 m** around your room leaves Shepard behind: recenter (double-click the right stick).
- **Steam's "verify files"** or a game update can remove the loader: run **Repair** in `MEVR-Setup.exe` from the
  downloaded release.
- **Scopes show a plain duplex reticle**, and the sniper scope's dark areas can show a black speckle
  (`[Sights] scopeCapturePost = 0` in `%LOCALAPPDATA%\MEVR\settings.ini` removes it, with the game's colour grade).
- **The galaxy map's travel question** may ignore the pointer's click; the assault rifle's red dot can sit off the
  sight when held with two hands.
- **Not code-signed yet:** SmartScreen or antivirus warnings (see [Get started](#get-started)).

More symptoms and fixes: [Troubleshooting](docs/troubleshooting.md) (your AI assistant can read it too). Still stuck?
Ask in #mevr-help on [our Discord](https://discord.gg/Djg98GERV9).

## Report a problem

**Having trouble? Join [our Discord](https://discord.gg/Djg98GERV9) and post in #mevr-help.** The [MEVR thread](https://discord.com/channels/747967102895390741/1568594747591884841) on the
[Flat2VR Discord](https://discord.gg/flat2vr) is there too.
Ask on Discord first: other players and the developer can often help right away, and it's the quickest way to find out
whether a problem is already known.

To report a bug, open **MEVR Setup > Report a problem** (or, in the game, the VR menu's **Advanced > Diagnostics > Report**). It saves
`MEVR-report-<date-time>.zip` on your Desktop: logs, settings and a summary, with your Windows user name, computer
name and e-mail addresses removed. **Nothing is uploaded**: you look at the zip and decide. Its **Open a GitHub
issue** button opens the [bug form](https://github.com/dnehring/MEVR/issues/new?template=bug.yml) with the versions
filled in; attach the zip there. After a crash, the setup and the menu offer a report themselves. For something
visual, a quick tap of both stick clicks saves what each eye sees.

## Credits

- **Halcyon:** [MassEffect1-VR](https://github.com/jrush64/MassEffect1-VR),
  [MassEffect2-VR](https://github.com/jrush64/MassEffect2-VR) and [MassEffect3-VR](https://github.com/jrush64/MassEffect3-VR)
  (GPL-3.0), the stereo renderers MEVR is built on: OpenXR, stereo, first person and head look are Halcyon's work.
- **Aeka0:** [Overlord](https://github.com/Aeka0/Overlord) (GPL-3.0): parts of the arm IK, two-hand aim, support grip
  and sight assist.
- **Aphar:** [MassFPS](https://www.nexusmods.com/masseffectlegendaryedition/mods/1731), studied for its first-person
  camera (none of its files are in the repository).
- **ME3Tweaks and llamathings:** LExSDKv2, LEBinkProxy and Legendary Explorer, the LE modding tools this work stands on.
- **ClarkCheekyKent:** [CheekyFoveatedDLSS](https://github.com/ClarkCheekyKent/CheekyFoveatedDLSS) (GPL-3.0), the
  fixed-foveation geometry of the DLSS option; DLSS itself is NVIDIA's.
- **Fonts:** Rajdhani (Indian Type Foundry) and Titillium Web (Accademia di Belle Arti di Urbino), SIL OFL 1.1.
- **Libraries:** [RmlUi](https://github.com/mikke89/RmlUi), [FreeType](https://freetype.org),
  [Dear ImGui](https://github.com/ocornut/imgui), [MinHook](https://github.com/TsudaKageyu/minhook),
  [AMD FidelityFX FSR 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR), the
  [Khronos OpenXR SDK](https://github.com/KhronosGroup/OpenXR-SDK), [OpenAL Soft](https://openal-soft.org) for 3D audio;
  for voice orders, Moonshine Voice, ONNX Runtime and llama.cpp (downloaded by the setup from their own releases).

## Licence

The project as a whole is [GPL-3.0](LICENSE): a build links Halcyon's GPL-3.0 renderers. Our original files are
[MIT](LICENSES/MIT.txt); every source file names its licence on its first line (`SPDX-License-Identifier`), and the
files containing Halcyon's or Overlord's code stay GPL-3.0-only. Third-party components keep their own licences, listed
in [NOTICE.md](NOTICE.md). The players' build contains no LExSDKv2. Details:
[docs/developers.md](docs/developers.md#licensing-in-detail).

Releases will be signed through SignPath Foundation's open-source programme ([code signing policy](docs/code-signing.md)).
The mod itself makes no network connections. MEVR Setup goes online to check for a new release when it opens
(`checkOnStart = 0` in `MEVR-Setup.ini` turns that off) and to download what you ask for.

## For developers

Building from source, hot reload, tests, the repository layout, how the mod hooks the engine, the voice orders'
downloads and the logs to attach by hand are in **[docs/developers.md](docs/developers.md)**. Each subsystem's design,
settings and logs are in [docs/systems/](docs/systems/) (mapped in [CLAUDE.md](CLAUDE.md)); how ME1's systems carry to
the sequels is in the [trilogy parity ledger](docs/trilogy-parity-ledger.md); the approach is in
[docs/development-approach.md](docs/development-approach.md), and sourced findings in [research/](research/README.md).
Contributions and reports are welcome.

For repeatable native performance QA, [the cafeteria test](tools/qa-cafeteria/README.md) supplies a protected
fake-headset walk, higher workload, head-turn capture and verified settings/save restoration.

Mass Effect is a trademark of EA International (Studio and Publishing) Ltd. MEVR is a fan project, not affiliated with
or endorsed by EA or BioWare.
