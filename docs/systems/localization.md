<!-- SPDX-License-Identifier: MIT -->
# Localization: MEVR's own text in the player's language

Since 2026-12-20 (an Italian player's request; the owner chose Italian first, then Spanish, French and German; Russian, Polish
and Mandarin wait for the owner's decision). Only MEVR's own text: the game's text is the game's.

## The pieces

| Piece | Where | What it does |
|---|---|---|
| Catalogs | `assets/menu/lang/<code>.po`, template `mevr.pot` | gettext; msgid = the English text; deployed with the menu (`ASI\menu\lang`) |
| Loader and lookups | `src/core/I18n.{hpp,cpp}` (mevr-core), tests `tests/I18nTests.cpp` | parses .po (contexts, plurals, escapes; fuzzy skipped), `Tr`, `TrF`, `TrC`, `TrN`, `TranslateMarkup` |
| The menu's text | `plugin/menu/MenuUi.cpp` `Ui::System::TranslateString` | RmlUi passes every text node of every document (and every data-bound text after its values went in) through it |
| C++-built text | `Tr("...")` / `TrF("... {0} ...", x)` at the source | the controller guide (`core/vr/MenuSettings` GuideTexts), voice and audio status, the settings page's status lines (`plugin/MainMenuSettings.cpp`) |
| The choice | `[Menu] language` in settings.ini: `auto` (default) or a code | `auto` = the game's language from its command line (`-OVERRIDELANGUAGE=ITA`, LE3's `-language=ITA`, LE1's `IT`/`IE`; the English-voice variants too), else Windows' display language, else English. The Comfort page's "This menu" group has the picker. A change reloads the menu's document |
| Tool | `tools/i18n.py` | `extract` (the template from the .rml and the C++ calls), `update` (every catalog in line), `check` (ctest `mevr-i18n`), `stats`, `todo CODE` / `fill CODE batch.json` (a translator's batches) |

## Rules for code

- **Every new player-facing English string goes through a lookup.** In .rml nothing is needed: the text node is the msgid. In
  C++: `Tr("Calibrate again")`; with values `TrF("The barrel points {0:.0f}\xC2\xB0 below the handle.", pitch)`: **numbered
  placeholders** (`{0}`, `{1}`), so a translator can move them; a translation that doesn't format falls back to the English.
  Counts: `TrN(n, "{0} scene", "{0} scenes")` (the plural rule is ours, by code: `i18n::PluralForm`).
- **Whole sentences, never English fragments glued together.** `"Walk toward " + where + "."` became three full sentences;
  where a phrase must go into a sentence it is a placeholder (`TrF("Cast from the game's power wheel: {0}.", gameWheel)`).
  Appending whole sentences (`a + " " + b`) is fine.
- Ambiguous short words: `TrC("switch", "On")`. Values written to settings or used as keys (`"snap"`, `"auto"`) are never
  translated.
- After changing text: `python tools/i18n.py update`, commit `mevr.pot` and the catalogs with the change. ctest `mevr-i18n`
  fails until then, or when a translation loses a placeholder, a `{{expression}}` or an inline tag.
- The lookups are game-independent and any-thread (`Select` swaps the catalog as one `atomic<shared_ptr>`). Each module has
  its own catalog: today only the host selects one (the menu); the mod (in-world labels) and MEVR Setup still show English.

## RmlUi notes

- `Factory::InstanceElementText` translates the raw text run (entities kept: `Body &amp; calibration`) before decoding,
  and parses the result as RML if it holds `<`; so a translation may carry inline tags. The lookup collapses whitespace runs
  and keeps one outer space either side (`i18n::TranslateMarkup`).
- `DataViewText` translates the built text after substitution: a C++ text already translated is looked up again and misses
  (harmless).
- Attributes are never translated: keep visible text out of attributes.
- Text with no spaces (Chinese, Japanese) needs `word-break: break-all` on the containers to wrap: add it with the first CJK
  catalog, with a CJK fallback font (`Rml::LoadFontFace(..., fallback_face = true)`; Noto Sans SC, OFL, subset to the
  characters used). Cyrillic needs a fallback too: Rajdhani has none.

## State (2026-12-20)

- Catalogs: it, es, fr, de, machine-drafted, waiting for native speakers' review (the reporter of the Italian request first).
- Not yet through the lookups: the performance modes' descriptions (`core/vr/PerformanceModes` Description), the resolution
  texts (`ms::SizeText`, `HeadsetSizesText`), SteamVR smoothing's status, MEVR Setup's C++ texts, the headset tour (a developer
  tool: stays English), in-world labels and hints drawn by the mod, the voice orders (English recognizer: a separate project).
- Needs the headset: `notes/headset-checklist.md` "Localization".

## The game's own language (2026-12-21)

The Italian player's actual ask was the **game** in Italian, not our menu: flat, and with other mods, it is; with MEVR it was
English. The cause was our start of the game, not the game: the autoboot in our loader (`src/loader` `BootFromLauncher`, given
`-game N` by Steam) and Setup's Launch build the game's `-OVERRIDELANGUAGE` / `-language=` from the launcher's
`LauncherConfig.cfg`, which exists only once a player has changed the launcher's own settings; without it they passed `INT`.
LEBinkProxy's autoboot does the same. A player who picked the language in Steam (the game's Properties > Language) never had
the file. Now a file without a `Language` falls back to Steam's language for the game, read from
`<library>\steamapps\appmanifest_1328670.acf` ("UserConfig", else "MountedConfig"; `install::launch::SteamLanguageLocale`,
tested in `InstallTests` TestLaunch). The launcher's file still wins when it names one. EA app installs have no manifest: still
the file, else English **[verify]** where the EA app keeps its language.

Where the mod still puts English into the game itself (the next pieces, in the mod's module, which selects no catalog yet):
- `game/TutorialHints`: the rewritten tutorial hints (heavy weapon, squad powers, squad orders) replace the game's own,
  translated, hint with English text.
- `game/SkycarPassenger`: the seated pose is looked up in `..._LOC_INT`; in another language that package is `LOC_<lang>`, so
  the pose falls back to none **[verify]**.
