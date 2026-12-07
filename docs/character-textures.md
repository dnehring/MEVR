# Enhanced squadmates

In **MEVR Setup**, select ME1, ME2 or ME3, then open **Enhanced squadmates**. Turn the setting on to use the included textures or off to restore the previous ones. Each game has its own setting. In the in-game **Body & calibration** page, **Open Setup after I quit** opens the same page after you exit.

If Setup has no pack for the selected game, click **Download pack**. Once the download completes, turn on **Enhanced squadmates**. Setup keeps a per-game download cache. The download alone keeps the setting off.

MEVR must be installed for the selected game, and the game must be closed for apply or restore. The launcher can stay open. Setup checks the original and replacement package hashes and updates the corresponding file-table entries. If another mod has since changed a preview package, Setup reports the conflict and leaves the edited package in place. The maps work with runtime neural rendering off.

## Authoring and local previews

The [character-texture skill](../tools/portrait-study/skills/author-neural-character-textures/SKILL.md) covers desktop framing, reference verification, UV baking, and a second-light check. The [squadmate study](../tools/portrait-study/squadmates.md) lists the target games and source tools.

The current Liara worktree previews are under `scratch/squadmate-studies`.

| Game | Preview | Manifest path below the study directory |
| --- | --- | --- |
| ME1 | Face bake, sclera and longer lashes | `liara-le1-presidium/native-swept-room-actor/liara-le1/liara-75/manifest.json` |
| ME2 | Shared ME3 face diffuse with ME2 alpha | `liara-me3-transfer/le2-install/liara-le2/liara-75/manifest.json` |
| ME3 | Face bake, lip relief and romance skin match | `liara-me3-transfer/lips/native-final/liara-le3/liara-75/setup-manifest.json` |

The ME2 download includes Miranda's existing ME2 face bake with its warm color pass, lashes and exposed-skin textures alongside Liara. `tools/portrait-study/package-miranda-le2.ps1 -GameRoot <install> -Rig <mevr-rig.exe> -Maps <maps> -Output <new directory>` applies those reviewed maps to the base and patch copies of her Normandy and squad actor packages and the native romance scene. The filenames used by the builder are listed in that script.

The ME3 download also includes Miranda's face and scalp, lower-gloss specular maps for her skin and the Cerberus suit window, and a skin match for her Citadel formal outfit. The package builder applies those maps to the native actors in the Citadel, Sanctuary, and endgame scenes and to the Citadel DLC variants. The hair rig is built by MEVR's separate rig workflow.

For Miranda, grade the approved ME3 diffuse atlas (including the lip and hairline work) with `skin-chroma.py` and `miranda-le2-skin-color.json`. The ME2 and ME3 face UV triangles match. Match the scalp to the graded face using the paired seam samples in `skin-continuity.py`. Use the Cerberus exposed-skin mask with `reduce-sheen.py` on the suit specular atlas. Check the cooked color against the warm ME2 reference on the same geometry under two lights. Place the reviewed maps in the folder passed to `tools/portrait-study/package-miranda-le3.ps1 -GameRoot <install> -Rig <mevr-rig.exe> -Maps <maps> -Output <new directory>`. The filenames used by the builder are listed in that script. It starts from stock packages and emits the native `manifest.json`.

For local validation, prepare one folder per game with its native `manifest.json` and the staged files it references. Place each folder under `payload/character-textures` next to Setup or pass its parent directory to `tools/package-release.ps1 -EnhancedSquadmates` for a local package. Setup copies the selected game's assets to its installed copy.

For player downloads, run `tools/portrait-study/package-squadmates.py <manifest> <game root> <output directory> --shared` for each supported game. For ME2 and ME3, use Liara's manifest and pass Miranda's with `--add-manifest <Miranda manifest>`. If two previews target the same game file, combine their edits in that package before building the archive. The ZIP stores identical cooked data once. Setup assembles each package from this shared data and the player's verified original files, then checks that the replacement's SHA-256 matches the reviewed package. Omit `--shared` to build a legacy archive.

Run `tools/package-release.ps1 -SquadmateAssetsOnly -SquadmateDownloads <output directory> -Games LE1,LE2,LE3` with the verified games. New shared archives stage in `dist/squadmates-v3`. The release script compares each source hash with `tools/portrait-study/squadmate-stock-baselines.json`, which records byte-for-byte checks against the Steam depot. This catches packages left behind by earlier previews even when the preview's own source hashes agree. Verify new source files against the depot before adding their SHA-256 pins. Use `-SquadmateTag` to stage a specific historical revision. Setup checks for newer downloads first and keeps older cached revisions available.

Use **Download again** with Enhanced squadmates off to refresh or repair a cached pack. Setup checks the archive before replacing that format's cache. When both formats are cached for a game, Setup uses the shared pack first.

Keep generated packages and baseline-dependent manifests outside version control. Build a new preview for the installed version if the package hashes differ. Mark camera fixtures, substitute actors and wardrobe swaps with `"staging_only": true`.

For verification use `--download-enhanced-squadmates`, `--enable-enhanced-squadmates`, `--character-textures-status` or `--restore-character-textures`. The authoring CLI also accepts `--apply-character-textures <manifest>` for a one-off preview. Pair each command with `--game <path to the game executable or game subfolder>`.
