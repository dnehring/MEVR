<!-- SPDX-License-Identifier: MIT
The GitHub release's text. tools/package-release.ps1 -Zip fills the {{...}} fields and writes
dist\MEVR-<version>-release-notes.md (this comment is dropped): {{changes}} is CHANGELOG.md's entry for the version.
Review changes to this template and the changelog before pushing a release tag. -->
# MEVR {{version}}: Mass Effect Legendary Edition in VR

VR for **Mass Effect Legendary Edition** on PC, played with motion controllers. Built on Halcyon's MassEffect1-VR,
MassEffect2-VR and MassEffect3-VR renderers. This release includes **Mass Effect 1**. Some packages also include
**Mass Effect 2 (a beta) and Mass Effect 3 (an alpha)**. The ZIP's README lists which games are included.

## Install

1. Download **{{zip}}** below and unzip it anywhere. Keep the `payload` folder next to `MEVR-Setup.exe`.
2. Start the game once and quit, so it creates its settings file.
3. Start your VR runtime (SteamVR, the Meta app or Virtual Desktop), then run **MEVR-Setup.exe** and press **Install**.
4. Press **Launch**. In the game, hold both thumbsticks (or press `\`) to open the VR menu.

If your package includes Mass Effect 2 or 3, pick it at the top of MEVR Setup's window, then Install and Launch it the same way.

Needs the games at version **2.0.0.48602** (Steam or the EA app, up to date). The zip's README.md has the details: what
Install changes, optional texture packs, uninstalling.

To install DLSS Super Resolution on a GeForce RTX PC, select it under **What goes in** before clicking **Install**.
Setup downloads the files for the selected game and caches them for repair.

## What's new

{{changes}}

What comes next, and what in this release still needs testing in a headset:
[the roadmap](https://github.com/dnehring/MEVR/blob/main/ROADMAP.md).

## Problems?

- [The troubleshooting guide](https://github.com/dnehring/MEVR/blob/main/docs/troubleshooting.md) covers the common ones.
- MEVR Setup's **Report a problem** saves a zip with the logs on your Desktop (nothing is uploaded); attach it to a
  [bug report](https://github.com/dnehring/MEVR/issues/new?template=bug.yml).

## Files

| File | What it is | SHA-256 |
|------|------------|---------|
| `{{zip}}` | The release: MEVR Setup and the mod | `{{zip_sha256}}` |

The optional DLSS files are a separate pre-release,
[`dlss-v{{version}}`](https://github.com/dnehring/MEVR/releases/tag/dlss-v{{version}}): {{dlss_assets}}. MEVR Setup
downloads them from there only when you select DLSS, and checks each one against the checksum in the release ZIP. Their
SHA-256 checksums are also in `MEVR-{{version}}-DLSS-SHA256SUMS.txt` there.

Built from commit `{{commit}}` (tag `v{{version}}`). Source code: https://github.com/dnehring/MEVR, GPL-3.0. Fan
project, not affiliated with or endorsed by EA or BioWare.
