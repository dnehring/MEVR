<!-- SPDX-License-Identifier: MIT -->
# 91: Reaching Nexus Mods and ME3Tweaks Mod Manager players (2026-11-25)

**Question (the owner, 2026-11-25).** MEVR ships only as `MEVR-Setup.exe` (research/33). The installer stays the preferred
route, but Nexus Mods users and ME3Tweaks Mod Manager (M3) users are cut out. How could MEVR also be released for them?

**[verify]** marks what ME3Tweaks or Nexus has to confirm, or what a test install has to settle. Nothing here is built yet.

## Summary

1. **Nexus: upload what we already ship.** Vortex has no Mass Effect Legendary Edition support (the community's own
   guides say so); LE players on Nexus install with M3 or by hand. A Nexus page can host the same `MEVR-<version>.zip`
   (Setup and payload), plus a manual-install zip. That reaches the Nexus audience with no code changes. The page text
   drafted for 0.4.0 is `dist/MEVR-mod-page.md` (local).
2. **M3 can't carry MEVR as a normal mod.** Its mod format refuses native code outright: "M3 mods cannot include .exe, .dll,
   or .asi files. Mods will always fail validation if these files are found." There are no install scripts, and no
   documented way for a mod to require an ASI. MEVR is mostly native code: three ASIs, our loader, the voice DLL and
   OpenAL Soft.
3. **M3's route for native mods is its ASI Manager.** It is a list curated by ME3Tweaks. Its rule: an ASI is listed only
   with source code available and a direct download link, "such as a github release". We meet both, since the project is
   GPL and every release is on GitHub. Each game's ASI would be one entry.
4. **What that needs from us: a self-sufficient ASI.** An ASI Manager install is one `.asi` file in `Binaries\Win64\ASI`.
   Today the ASI expects the folders Setup lays down beside it, plus Setup's other steps (below). The work is to make the
   ASI start correctly with nothing beside it and to say in VR what it can't do alone. The cockpit package can ride as an
   ordinary M3 content mod (a `[CUSTOMDLC]`), since `.pcc` files are allowed.
5. **Recommended order:** (1) a Nexus page with the Setup zip and a manual zip, which needs no code; (2) the
   self-sufficient ASI, then ask ME3Tweaks to list it; (3) the cockpit as an M3 content mod, optional.

## 1. What Setup does today, and the M3 route for each step

From `src/install` (`Installer.cpp`, `Detect`, `GameSettings`, `Toc`, `Voice`, `Bodies`) and research/33:

| Setup step | Files or edits | Through M3? | What it would take |
| --- | --- | --- | --- |
| The mod: `LE{1,2,3}MEVR.asi` in `Binaries\Win64\ASI` | 18-19 MB each | **ASI Manager** (curated listing) | The listing; the ASI must run alone (rows below) |
| ASI loader: our `bink2w64.dll`, also in `Game\Launcher` | dll | No (a dll) | M3's own loader, LEBinkProxy, which `install::ClassifyBink` already accepts. **[verify]** that M3 installs it whenever an ASI is installed |
| Launcher autoboot (`-game N`, research/33 section 12) | our loader in `Game\Launcher` | No | M3's own launcher bypass (LEBinkProxy's "bypassing the launcher"); players launch from M3 |
| Menu assets `ASI\menu\*.rml/.rcss` (`MainMenu.cpp:1110`, `MainMenuSettings.cpp:250`) | text | No folder header for Win64 found | Embed in the ASI as resources and serve them through our RmlUi file interface (`menu/MenuUi`); `[Menu] assets` still overrides for development |
| Fonts `ASI\fonts\*.ttf` (`MainMenu.cpp:1114`, `Calibration.cpp:494`, `PowerWheel.cpp:148`, `GalaxyHologram.cpp:312`, `SquadPlaceDraw.cpp:183`) | about 1 MB, OFL | No | Embed as resources (RmlUi and FreeType load from memory); keep the OFL texts in the ASI's resources and on the release page |
| OpenAL Soft `ASI\audio\soft_oal.dll` (`OpenAlSoft.cpp:208`) | dll, LGPL | No | Optional: without it the game keeps its own audio (`[Audio] spatial = game`; a log line already says so). Or the ASI could carry it and write it to `%LOCALAPPDATA%\MEVR` at first start; the LGPL needs the source offer kept (the release page). Ask ME3Tweaks before doing that: it is native code arriving by another route |
| Voice `ASI\voice\MEVR-Voice.dll`, ONNX Runtime, models | about 12 MB, dlls | No | Optional already (`plugin/Voice`: no DLL, voice off, one log line). The menu's Voice page should then say "needs the full installer" rather than look broken |
| Halcyon's `MELEVR.ini` (release values), `MELE2VR.ini`, `MELE3VR.ini` | ini | No folder header found **[verify]** | The host writes `ini::HalcyonReleaseIni`'s text itself when the file is missing, at attach before Halcyon reads it (the install library's function moved to `core/` or shared) |
| VR game settings in `GamerSettings.ini` and `BIOEngine.ini` (borderless window, VSync, the stereo target) | key edits | No | Most already arrive from the mod at run time (`game/SystemSettings`, `FirstStartEyeSize`). The borderless window and the render size apply only at the next launch: a first-start panel in VR, "Restart the game once to finish setup", after the mod writes them, recorded so they can be restored |
| Halcyon's upstream `dxgi.dll` set aside | rename | No | Detect it at attach and say so in VR and the log ("Remove MELE-VR's dxgi.dll: it conflicts"); M3 can't rename it for us |
| Cockpit `BIOG_MEVR_Cockpit.pcc` + `PCConsoleTOC.bin` entry (`install/Toc`) | 31 MB package | **Yes, as a content mod** **[verify]** | A `[CUSTOMDLC]` mod, `DLC_MOD_MEVRCockpit`, with its own TOC (M3 makes DLC TOCs). The mod must find the package in a DLC folder as well as in CookedPCConsole **[verify]: LE1 loading a seek-free package from a custom DLC by name** |
| Moving bodies (`payload\rig\mevr-rig.exe`, builds packages on the player's machine) | exe | No | Stays a Setup-only feature. The ASI already runs without the built bodies |
| Manifest and Uninstall (`ASI\MEVR-install.json`) | json | M3 deletes the ASI; our ini edits stay | The first-start panel's settings recorded in `%LOCALAPPDATA%\MEVR`; an in-menu "Put my game settings back" (Advanced > Diagnostics) for M3 players |
| Report a problem (`MEVR-Setup --report`) | exe | No | In-game Advanced > Diagnostics > Report needs Setup (`plugin/ReportRequest`). Without it, write the redacted zip from the host, or point to the log folder |
| Update check | | M3's updater is for its own mods | The ASI Manager lists versions itself. Our in-game check against GitHub could stay **[verify] that ME3Tweaks accepts it** |

**[inference]** A "self-sufficient ASI" helps Setup players too: a missing or damaged `menu` or `fonts` folder (antivirus,
a partial copy) stops being a broken menu.

## 2. M3's mod format, as documented

Read 2026-11-25 from ME3Tweaks' GitHub documentation, which calls itself "current as of Build 122". The old me3tweaks.com
moddesc page says it is deprecated for Mod Manager 5.x and below.

- **Native code refused:** `moddesc.ini.md`, "Mod restrictions": no .exe, .dll or .asi, a hard validation failure. ASIs
  "can be installed through ASI Mod Manager in the Mod Management menu".
- **Task headers documented:** `[BASEGAME]` (BIOGame/CookedPC), `[CUSTOMDLC]`, the official DLC headers, and LE1's
  `[GAME1_EMBEDDED_TLK]` (cmmver 7.0+). No header for `Binaries\Win64` or the game root was found **[verify] with
  ME3Tweaks; the docs stop at 6.2 apart from the 7.0 TLK note**.
- **Options:** `altfiles`/`altdlc` with `COND_MANUAL`, `OptionGroup`, `CheckedByDefault`. These are enough for the
  cockpit mod's choices.
- **No dependency on an ASI:** only `requireddlc`. A cockpit content mod can't require the MEVR ASI; its page and
  description must say so **[verify] whether a newer moddesc has an ASI requirement**.
- **Deployment:** Mod Utils > Deploy makes the 7z. Mods for moddesc 6.0+ not deployed by M3 warn end users. Packages must
  be decompressed for ME3Tweaks' updater service.
- **ASI listing rule** (me3tweaks.com/mods/asi): "ASI mods that do not have source code available and a direct link to
  their download (such as a github release) are not listed here." No submission process is published. Contact ME3Tweaks
  (their Discord); that is the owner's to do.

## 3. Nexus

- Vortex: no Mass Effect Legendary Edition support. A Nexus community guide for LE: "You can't use Vortex to install
  mods in Mass Effect Legendary Edition!!!" Players use M3 or install by hand.
- So a Nexus release is files on a page: the Setup zip (main file), a manual-install zip, and a link to GitHub for
  source and symbols. Nexus hosts installers that ship executables (texture installers, for example); every upload is
  virus-scanned **[verify] Nexus' current file rules before the first upload, and whether the Setup's unsigned exe is
  flagged; code signing (docs/code-signing.md) would help**.
- **The manual-install zip** is `payload\` laid out as the game's folders. The player copies it into
  `Game\ME1\Binaries\Win64` (and the launcher folder for autoboot), then applies the settings by hand. That is the README
  section "Install by hand". It loses uninstall, Repair and the settings backups, so the page should recommend Setup.
- `modsite`/`nexuscode` in a moddesc tie an M3 content mod (the cockpit) to its Nexus page for updates, if ME3Tweaks
  whitelists it.
- **Nexus' own rules for the page:** our third-party licences go in the zip as now (`licenses\`). Texture packs are never
  bundled (research/33 section 3).

## 4. Steps, if the owner wants the M3 route

1. **Embedded assets.** Add `assets/menu` and the fonts to the host ASI as RCDATA resources (a generated `.rc` from
   CMake). In `menu/MenuUi`'s file interface and the font loaders, a missing `AsiDir()/menu` or `AsiDir()/fonts` reads the
   resource instead. Log `menu: using the built-in menu assets`. Test: delete `ASI\menu` and `ASI\fonts` on the fake headset;
   the menu and the power wheel still draw (`mevr-menu-preview --builtin`).
2. **Halcyon's ini at attach.** Move `ini::HalcyonReleaseIni` where the host can call it. Write `MELEVR.ini` (and the
   sequels' files) if missing, before Halcyon's `LoadFromIni`. Test: deploy without the ini; `MELEVR_Log.txt` shows the
   release values.
3. **First start without Setup.** If `ASI\MEVR-install.json` is missing, the mod applies the VR game settings that need a
   restart, records them in `%LOCALAPPDATA%\MEVR\settings-backup.json`, and shows one VR panel: what it changed, "restart
   once". Advanced > Diagnostics gets "Put my game settings back". Test on the fake game: settings set, then restored
   byte for byte.
4. **Say what's missing.** The menu's Voice and Sound pages, and Display > Optional content, show "needs the MEVR
   installer" with the release page's address when their files are absent (`SetupRequest.cpp` already checks for the
   voice DLL). A conflicting upstream `dxgi.dll` is named at attach.
5. **Release assets.** `package-release.ps1 -Zip` also writes the three ASIs as separate files beside the zip (the direct
   links the listing needs) and a `MEVR-<version>-manual.zip`.
6. **Ask ME3Tweaks** (the owner): list `LE1MEVR.asi` / `LE2MEVR.asi` / `LE3MEVR.asi` in the ASI Manager; confirm their
   loader is installed with an ASI; confirm a cockpit CUSTOMDLC mod is acceptable; ask whether a mod can require an ASI.
7. **Optional: the cockpit mod.** A moddesc 7+ mod with `[CUSTOMDLC] sourcedirs = DLC_MOD_MEVRCockpit`, deployed with M3.
   The mod's cockpit loader also looks for the package under `BIOGame\DLC\DLC_MOD_MEVRCockpit\CookedPCConsole`.

## Sources

- ME3Tweaks Mod Manager documentation index, "current as of Build 122":
  https://github.com/ME3Tweaks/ME3TweaksModManager/tree/master/documentation (`moddesc.ini.md`,
  `officialdlc_and_basegame.md`, `alternates.md`, `moddeployment.md`, `game1_tlk_merge.md`)
- The old moddesc page (deprecated): https://me3tweaks.com/modmanager/documentation/moddesc
- ME3Tweaks' ASI mod list and its listing rule: https://me3tweaks.com/mods/asi
- LEBinkProxy, ME3Tweaks' loader with launcher bypass: https://github.com/ME3Tweaks
- Nexus community guide on Vortex and LE: https://www.nexusmods.com/masseffectlegendaryedition/mods/770?tab=docs
