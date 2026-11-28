<!-- SPDX-License-Identifier: MIT -->
# Generated animation, re-rigged characters, QA combinations

The three tool folders as CLAUDE.md described them (their READMEs are the reference). Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## tools/motion

- `tools/motion/`: our generated animation (since 2026-11-19, the owner: author and maintain the flow): NVIDIA ARDY text-to-motion
  from the owner's game-asset-pipeline (`I:\game-asset-pipeline`, WSL2) retargeted onto ME skeletons, `ardy-clip.py generate |
  skeleton | retarget | metrics | self-test` (README there: the flow, the `mevr-clip` format, licences). Any change to the flow
  goes into its README and self-test; skeleton TSVs are game data and stay local.

## tools/rig

- `tools/rig/`: re-rigged characters (since 2026-11-19, the foundation for hair and soft tissue on any character): `mevr-rig`
  adds hair chains (generated from the hair mesh) and soft-tissue bones to a character's meshes from the player's own game
  files, into a package of ours (materials as imports), per a plan in `tools/rig/plans/` (ME3 Miranda: `le3-miranda.jsonc`);
  `install.ps1` for development installs; the mod wears them through `engine/GameAdapter.hpp` `kHairStandIns` and drives
  the bones in `engine/HairPose` (README there: the flow, what the tool edits, placing regions). Built packages are game data.

## tools/qa-combos

- `tools/qa-combos/`: QA combinations on every game without a hand-made save (since 2026-11-23, T61, research/88, the owner: "many
  combinations for all games to properly QA"): a spec per combination (class, powers and ranks, ME3's evolutions, the equipped
  power, weapons, squad, level, place, console lines, `probe: cast`), `combo.py plan|save|console|check|matrix` (the sequels' class
  and powers by the save: `le2-save.py`'s encoder, shared by `le3-save.py`, re-encodes byte for byte; ME1's powers by its bonus-talent
  cheats; each says what it couldn't set), `run.ps1` steps through specs or a matrix in the running game (`load.ps1` of the written
  `Save_09NN`, the grants, the wheel's equip, `mevr qa status` checked, the cast through `powers.ps1 -OnlyPower`), `classes.json`
  generated from the power census (`classes.py`). `mevr qa status|place|power|rank` (`game/QaCombo`): ME2's power classes load with
  their class package (`SFXEngine.LoadSeekFreeObject("SFXGamePawns.SFXCharacterClass_<Class>")`, BIOEngine.ini's DynamicLoadMapping).
  ctest `mevr-qa-combos`; the skill `qa-combinations`. Generated saves are game data: in the career folder for the run, moved aside by restore.
