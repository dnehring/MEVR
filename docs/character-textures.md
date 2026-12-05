# Experimental character textures

In **MEVR Setup**, select ME1, ME2 or ME3, then open **Character textures**. In the in-game **Body & calibration** page, **Open Setup after I quit** opens the same page after you exit. Choose a local preview's `manifest.json` and select **Apply preview**. Use **Restore previous textures** to turn it off or switch to another preview. Each game has its own setting.

MEVR must be installed for the selected game, and the game must be closed for apply or restore. A preview replaces cooked packages on disk. Its maps work with runtime neural rendering off. Setup checks the original and staged package hashes and updates the corresponding file-table entries. If another mod has since changed a preview package, Setup reports the conflict and leaves the edited package in place.

## Authoring and local previews

The [character-texture skill](../tools/portrait-study/skills/author-neural-character-textures/SKILL.md) covers desktop framing, reference verification, UV baking, and a second-light check. The [squadmate study](../tools/portrait-study/squadmates.md) lists the target games and source tools.

The current Liara worktree previews are under `scratch/squadmate-studies`.

| Game | Preview | Manifest path below the study directory |
| --- | --- | --- |
| ME1 | Face bake, sclera and longer lashes | `liara-le1-presidium/native-swept-room-actor/liara-le1/liara-75/manifest.json` |
| ME2 | Shared ME3 face diffuse with ME2 alpha | `liara-me3-transfer/le2-install/liara-le2/liara-75/manifest.json` |
| ME3 | Face bake, lip relief and romance skin match | `liara-me3-transfer/lips/native-final/liara-le3/liara-75/setup-manifest.json` |

Generated game packages and their baseline-dependent manifests are local. Build a new preview for the installed version if the package hashes differ. Mark any camera fixture, substitute actor or wardrobe swap with `"staging_only": true` so Setup rejects it as a gameplay preview.

The CLI accepts `--apply-character-textures <manifest>`, `--character-textures-status` and `--restore-character-textures`. Pair each command with `--game <LE installation path>`. Select an executable or game subfolder for the intended title.
