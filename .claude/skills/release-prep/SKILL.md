---
name: release-prep
description: Prepares a players' release of MEVR and prepares main for the owner's push - both build trees and the tests, check-spdx and check-okf, the version written once in CMakeLists.txt and its CHANGELOG entry, tools/package-release.ps1 with its refusals and flags (sequels, cockpit, voice, audio, rig, zip and symbols), MEVR Setup tested only on a fake game, a fresh install's settings compared with the owner's tuned ones, what never ships (LExSDKv2-linked builds, game data, game art, PDBs on the release page), and the review of origin/main..main before the owner pushes (no-reply email, no personal paths, dumps, binaries or decompiled code, only main). Use when the owner asks for a release, a version bump, a release zip or release notes, when checking that main is ready to push to the public repository, or before tagging v<version>.
---

# Preparing a release and a push

The repository is public (`origin` = github.com/dnehring/MEVR). **The owner pushes and publishes; never push, tag-push or
upload yourself.** Packaging is local only (`dist\` is gitignored); CI's `release.yml` builds the zip as an artifact on a
`v*` tag and publishes nothing. The record of what is done and left: `docs/release-checklist.md` (sections 1 and 5).

## 1. The checks (all must pass)

```powershell
cmake --build build-trilogy --config Release          # LE1-3 development builds (contains the LE1-only build)
cmake --build build-mono --config Release             # the players' build: -DMEVR_HOT_RELOAD=OFF, no LExSDKv2
ctest -C Release --test-dir build-mono                # package-release runs this too (mevr-tests, shaders, rva table, okf)
python tools/check-spdx.py                             # every file we own has its SPDX line (--summary for counts)
python tools/check-okf.py docs/knowledge               # the gotchas bundle
```
While a game runs, build at Idle priority (`tools/build.ps1`; CLAUDE.md "Build"). Player deploys have **one owner session**:
don't deploy over the game folder from a release lane; check `tools/deploy-claim.ps1 -Status` (`deploy-asi.ps1` refuses while
another holder holds `deploy-claim.ps1` or `tools/game-slot.ps1`), and check `tools/le2-halcyon-run/run-lock.ps1 -Status`.

## 2. Version and changelog

- The version is written **once**: `project(MEVR VERSION x.y.z ...)` in `CMakeLists.txt` (three numbers). Everything else
  (the generated `mevr/Version.hpp`, the `.rc` files, ProductVersion `<version>+<commit>`, the menu's About) follows it.
  Never edit a version literal anywhere else.
- `CHANGELOG.md`: rename `## Unreleased` to `## x.y.z (YYYY-MM-DD)` and start a new empty `## Unreleased` above it. Entries
  are player-facing (what changes in the headset), not commit notes. `-Zip` copies this entry into the release notes
  (`.github/release-notes-template.md`).
- Commit (standing permission), then tag `v<version>` on that commit locally if the owner wants it; package-release warns
  without the tag and refuses a different `v*` tag on HEAD.

## 3. Package

```powershell
tools\package-release.ps1 -Zip                              # the three games (the default -Games LE1,LE2,LE3 since 2026-12-17)
tools\package-release.ps1 -Games LE1 -Zip                   # ME1 alone: never a players' release (0.5.5's mistake)
```
Flags (from its header; none other exist): `-Version` / `-Tag` only confirm CMake's version, `-NoBuild`, `-Zip`,
`-AllowDirty`, `-SkipTests`, `-LexSdkPermission`, `-CockpitPackage <pcc>`, `-NoCockpit`, `-NoVoice`, `-NoAudio`, `-NoRig`,
`-Games`. It **refuses**: a changed tracked file or a release submodule off its pointer (`-AllowDirty` makes `-dirty`
binaries: never for a real release); any other version (flag, tag, binary resource, commit); a missing SPDX line; a failing
ctest; an ASI linking LExSDKv2 on any game (`-LexSdkPermission` only with its author's written agreement: there is none);
a missing licence text, cockpit package, `MEVR-Voice.dll` or published `mevr-rig` of this commit. It warns on a cockpit
package older than `tools/cockpit` / `concept/assets/game-ready`: rebuild it with `tools/cockpit/package` first.
Output: `dist\MEVR-<version>\`, with `-Zip` the zip, `-SHA256SUMS.txt`, `-release-notes.md`, and the symbols zip.

## 4. Setup, on a fake game only

Never run MEVR-Setup's install/uninstall on the real game for a test. `tools\setup\test-fake-game.ps1` (`scratch\fakegame`;
default `-Games LE1,LE2,LE3`; `-Payload <folder>` to test the packaged `payload`, `-Voice` for the real downloads,
`-Setup <old MEVR-Setup.exe> -Trace <folder>` to prove ME1's install unchanged between two builds). Pages offline:
`MEVR-Setup.exe --preview <folder>`. A real install, Repair, Uninstall and Launch per game is the owner's ([H] in the checklist).

## 5. Defaults: the owner's dev settings ship

Compare a fresh install's settings with the owner's tuned ones before QA: the shared `%LOCALAPPDATA%\MEVR\settings.ini`
(and the old `ASI\LE1MEVR.ini`) and the active `MELEVR.ini` profile against what `ini::HalcyonReleaseIni` /
`tools/deploy-asi.ps1` write fresh and the code defaults (docs/systems/installer-and-release.md, "The owner's dev settings are the shipped defaults").
A difference the owner tuned is a candidate default: **ask before changing a player-facing default**. Balanced must still
equal the shipped performance defaults (research/60). After a game update, `tools/inventory-game.ps1` (exe 2.0.0.48602).

## 6. What never ships

- Anything linking LExSDKv2 (no licence), on any game; `package-release` checks every ASI.
- Game data: dumps, decompiled or spliced exes, `gameart` caches, scope/menu art from the game's movies, built rig or body
  packages (Setup builds them on the player's machine), saves, recordings, snapshots, skeleton TSVs, `scratch\thespian`.
- Texture packs (Nexus terms: Setup points at the pack's page).
- PDBs on the release page (since 0.4.0 the symbols zip is the owner's archive only: it records build-machine paths).
- The CI release has no cockpit and no body builder (`-NoCockpit -NoRig`); a local release includes our own cockpit
  package (MIT models, Git LFS) only when built from the current models.

## 7. Preparing main for the owner's push

```powershell
git fetch origin
git log --format='%h %ae %ce %s' origin/main..main      # every author and committer: 17148851+dnehring@users.noreply.github.com
git diff --stat origin/main..main                        # look for binaries, dumps, recordings, snapshots, *.pcc, *.pdb
git diff origin/main..main | Select-String -Pattern "C:\\Users|AppData\\Local\\Temp|$env:USERNAME"   # personal paths
python tools/check-spdx.py
```
Also: no near-whole reconstructed game code or decompiler output in notes/research; `notes/publication-audit.md` stays
local; push only `main`, never `backup/pre-rewrite-main`, `worktree-agent-*` or `claude/*` branches. A wrong email or a
committed file that must not be public needs a history rewrite: in a temp worktree with a compare-and-swap `update-ref`,
and only with the owner's yes. Report to the owner: the range, the version, the checks run and anything found; they push.
