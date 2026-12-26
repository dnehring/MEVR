# Notices

ME VR Attempt is free software: you can redistribute it and/or modify it under the terms of the
GNU General Public License as published by the Free Software Foundation, version 3 of the
License ([LICENSE](LICENSE)). It is distributed WITHOUT ANY WARRANTY; see the license.

Copyright (C) 2026 ME VR Attempt contributors.

The project was MIT-licensed until 2026-10-08, when it moved to GPL-3.0 to build on Halcyon's
GPL VR mods.

## Licensing per file

- **The whole is GPL-3.0** (`LICENSE`, also `LICENSES/GPL-3.0-only.txt`): the host ASI links Halcyon's
  GPL-3.0 code, so the mod as built is a GPL-3.0 work.
- **Our original files are MIT** (`LICENSES/MIT.txt`, Copyright (c) 2026 ME VR Attempt contributors).
  Every source file says which applies on its first line: `SPDX-License-Identifier: MIT` or
  `SPDX-License-Identifier: GPL-3.0-only`; SteamVrSettings.cpp also retains BSD-3-Clause for Valve's ABI declarations.
  `python tools/check-spdx.py` lists files without one.
- **GPL-3.0-only, because they contain GPL code:** all of `src/halcyon/` (Halcyon's files and our seam
  header `mevr_bridge.h`), the Overlord-derived files in the table below (`src/core/ik/ArmPose.*`,
  `TouchReference.*`, `TwoHand.*`, `src/core/vr/Sights.*`, `src/core/vr/Ads.*`, `src/engine/BonePose.cpp`,
  `src/game/GamepadMapping.*`) and `notes/upstream-halcyon/*.patch`. Neither Halcyon nor Overlord
  says "or later", so neither do we.
- **Third-party code keeps its own licence** (the table below): `third_party/`, `external/fsr1` and the
  submodules carry no identifier of ours.
- Docs and data files without an identifier (Markdown, notes, research) are MIT unless marked.
- **The Mako cockpit's models** (`concept/assets/game-ready/` and the eleven source models the packager reads under
  `concept/assets/`, on Git LFS; research/47 and 48) are MIT: Tripo-generated parts
  (made on the project owner's paid Max subscription, so the generating user holds all rights to them under Tripo's
  Terms of User Agreement section 5.2.2, 2025-07-11) and our own hull geometry; see the README there. The raw
  outputs, concept images and working files are not in the repository.
- **The power VFX's Biotic Charge dash** (`src/core/vr/VfxDash.*`, research/86 section 9) ports the clock and the arrowhead
  mesh of Resonance Blast from the project owner's own game, Jupiter's Stone (its asset pipeline's
  `runners/resonance_timeline.py` and `runners/vfx_shell_mesh.py`): the owner's work, brought in as MIT (the owner,
  2026-11-23). No third-party VFX pack content is in the repository (research/86 section 7.2).

Code it contains from other projects keeps its own license and notices:

`src/install/SteamVrSettings.cpp` includes a minimal ABI prefix adapted from Valve Corporation's
[OpenVR openvr.h](https://github.com/ValveSoftware/openvr/blob/master/headers/openvr.h): the first seven
IVRSettings_003 slots and the dynamically loaded initialization entry points. Copyright (c) 2015, Valve
Corporation. BSD-3-Clause; the full notice, conditions and disclaimer are retained in
[LICENSES/BSD-3-Clause-Valve.txt](LICENSES/BSD-3-Clause-Valve.txt). No OpenVR binary is bundled;
MEVR Setup loads the user's installed SteamVR API. The implementation surrounding the ABI is original MIT code.
The optional launcher prototype also uses the unmodified OpenVR v2.5.1 header in `third_party/openvr/`, under
BSD-3-Clause (Valve Corporation; the full license is beside it). It loads the installed API and bundles no OpenVR binary.
The developers' fake-headset driver (`tools/fake-headset-driver`, never packaged) is built against the unmodified OpenVR
v2.5.1 `openvr_driver.h` in the same folder, under the same license.

| Code | Where | License |
|------|-------|---------|
| Halcyon's [MassEffect1-VR](https://github.com/jrush64/MassEffect1-VR) and [MassEffect2-VR](https://github.com/jrush64/MassEffect2-VR) (Copyright (C) 2026 Halcyon), [MassEffect3-VR](https://github.com/jrush64/MassEffect3-VR) (`cfd40019450d3469b44a9b155f03e0263a61f787`) | `src/halcyon/le1`, `src/halcyon/le2`, `src/halcyon/le3` (imported verbatim, then modified; see the README there) | GPL-3.0 |
| [Overlord](https://github.com/Aeka0/Overlord) (Aeka0): the arm orientation, elbow pole, subtree transfer and 1.25x arm stretch of `hands/pose_solver.hpp`, adapted | `src/core/ik/ArmPose.cpp`, `src/core/ik/ArmPose.hpp` (marked in the files) | GPL-3.0 |
| [Overlord](https://github.com/Aeka0/Overlord) (Aeka0): the canonical Touch controller frame of `touch_controller_reference.hpp` (offset and 20.6 degree pitch from the OpenXR grip), adapted | `src/core/ik/TouchReference.cpp`, `src/core/ik/TouchReference.hpp` (marked in the files) | GPL-3.0 |
| [Overlord](https://github.com/Aeka0/Overlord) (Aeka0): the support grip's acquire/release lease of `gameplay/support_grip.hpp` and its default distances, adapted | `src/game/GamepadMapping.cpp` (`UpdateSupportGrip`), `src/game/GamepadMapping.hpp` (marked at its declaration) | GPL-3.0 |
| [Overlord](https://github.com/Aeka0/Overlord) (Aeka0): the two-hand aim of `gameplay/weapon_profile.hpp` (`aimed_rotation`) and the retain-at-the-two-hand-pose and coincident-hands rules of `grip_presenter.hpp`, adapted | `src/core/ik/TwoHand.cpp`, `src/core/ik/TwoHand.hpp`, `src/engine/BonePose.cpp` (`ApplySupport`) (marked in the files) | GPL-3.0 |
| [Overlord](https://github.com/Aeka0/Overlord) (Aeka0): the critically damped, speed-limited eye-distance transition of `gameplay/ads_comfort.hpp` (`transition::update`), adapted from one distance along the barrel to a vector across the sight line (the sight alignment assist, research/21 section 8) | `src/core/vr/Sights.cpp` (`AssistSpring::Update`), `src/core/vr/Sights.hpp` (`AssistSpring`, `Assist`) (marked in the files) | GPL-3.0 |
| [Overlord](https://github.com/Aeka0/Overlord) (Aeka0): the ADS corridor (entry and exit limits, far extension, 100 ms dwell and hysteresis), its smooth approach weight and the per-optic eye-distance assistance (5 / 10 / 15 cm, the distance weights, the relief clamp and the thermal transition's faster spring) of `gameplay/ads_alignment.hpp`, `controller_ads.hpp` (`ads_policy::consume`) and `ads_comfort.hpp`, adapted to tracking meters with an eye-to-sight reach added (aiming down the sight, research/21 section 15) | `src/core/vr/Ads.cpp`, `src/core/vr/Ads.hpp` (marked in the files) | GPL-3.0 |
| [RenIK](https://github.com/MMMaellon/renik) (Copyright 2020 MMMaellon) and its GDScript port [RenIK in GDScript](https://github.com/V-Sekai/renik/tree/gdscript) (Copyright (c) 2023 Lyuma), read at `064158b3` and `9d6cbc9c`: the foot placement's two states and a standing foot's reasons to step, the gait loop (one phase, the right foot half a cycle behind, a stance and a swing whose share grows with speed, the eased speed), the swing's vertical tangents, the lift growing with the step, the toe-off and the heel strike of `renik_placement.gd` / `renik_placement_gait.gd`, ported to seconds and metres with our own cadence, landing and no-crossing rules (research/79) | `src/core/ik/Stepping.cpp`, `src/core/ik/Stepping.hpp` (their copyright lines and MIT notice kept in the files) | MIT |
| [OpenXR Toolkit](https://github.com/mbucchia/OpenXR-Toolkit) (Matthieu Bucchianeri): the idea of its post-processing contrast (a blend toward smoothstep), rewritten and applied per channel; no code copied | `src/core/vr/Colour.cpp` (research/27) | MIT (concept only) |
| [MinHook](https://github.com/TsudaKageyu/minhook) (Tsuda Kageyu), also compiled into our ASI loader `bink2w64.dll` (`src/loader`, research/33); modified (`[MEVR]` in `src/hook.c`: it freezes the process's own threads, found by NtGetNextThread, not a whole-system snapshot) | `third_party/minhook/` | BSD-2-Clause (`third_party/minhook/LICENSE.txt`) |
| [Dear ImGui](https://github.com/ocornut/imgui) (Omar Cornut) | `third_party/imgui/` | MIT (`third_party/imgui/LICENSE.txt`) |
| [Rajdhani](https://github.com/google/fonts/tree/main/ofl/rajdhani) (Copyright (c) 2014 Indian Type Foundry), SemiBold and Bold, unmodified | `third_party/fonts/` (deployed to `ASI\fonts`) | SIL OFL 1.1 (`third_party/fonts/Rajdhani-OFL.txt`) |
| [Titillium Web](https://github.com/google/fonts/tree/main/ofl/titilliumweb) (Copyright (c) 2009-2011 Accademia di Belle Arti di Urbino and students of MA course of Visual design), Regular and SemiBold, unmodified | `third_party/fonts/` (deployed to `ASI\fonts`) | SIL OFL 1.1 (`third_party/fonts/TitilliumWeb-OFL.txt`) |
| [Tripo](https://www.tripo3d.ai) (Holymolly Ltd): the generated chair, front cockpit, joystick, throttle, console, side-pane, repair-button and extraction-lever parts of the Mako cockpit, repaired, split and decimated by `tools/cockpit`; generated on a paid (Max) subscription, under which section 5.2.2 of Tripo's Terms of User Agreement (2025-07-11) gives the user all rights to the outputs, including distribution and licensing | `concept/assets/game-ready/` (its README) and the packager's source models under `concept/assets/` (Git LFS) | MIT (ours; Tripo keeps only a non-exclusive licence to display them in its service) |
| [RmlUi](https://github.com/mikke89/RmlUi) 6.3 (Copyright (c) 2008-2014 CodePoint Ltd, Shift Technology Ltd, and contributors; (c) 2019-2026 The RmlUi Team, and contributors): the UI library of our VR main menu, and its Direct3D 11 renderer (`Backends/RmlUi_Renderer_DX11.cpp`, compiled from the submodule, wrapped by `src/plugin/menu/MenuRenderer.cpp`) | `external/RmlUi` (submodule, tag 6.3) | MIT (`external/RmlUi/LICENSE.txt`) |
| [FreeType](https://freetype.org) 2.13.3, RmlUi's font engine. Portions of this software are copyright (c) 2024 The FreeType Project (www.freetype.org). All rights reserved. | `external/freetype` (submodule, tag VER-2-13-3) | The FreeType License (FTL, chosen of its FTL / GPLv2 dual licence; `external/freetype/docs/FTL.TXT`) |
| [AMD FidelityFX Super Resolution 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR) (Copyright (c) 2021 Advanced Micro Devices, Inc.; `ffx_a.h` also Copyright (c) 2014 Michal Drobot for the float approximations): the shader headers `ffx_a.h` and `ffx_fsr1.h`, unmodified, embedded at build time and compiled at run time for the eye upscale (core/vr/Upscale, plugin/Upscale, research/32) | `external/fsr1/` | MIT (`external/fsr1/LICENSE.txt`) |
| [Lucide](https://lucide.dev) icons (Copyright (c) Lucide Contributors): a few of our menu icons are drawn on the same 24-unit grid and some simple shapes share its coordinates (the download arrow, the three-line menu, the crosshair ticks); the icons are our own point lists, credited out of caution; Lucide's licence text (with Feather's MIT notice for the icons it derived from Feather) is `third_party/lucide/LICENSE.txt`, shipped as `licenses\Lucide-ISC.txt` | `src/plugin/menu/MenuDecorators.cpp` | ISC |
| The landing page's 3D pictures: parts of [three.js](https://github.com/mrdoob/three.js) r187 (Copyright 2010-2026 three.js authors) and [cannon-es](https://github.com/pmndrs/cannon-es) 0.20.0 (Copyright 2015 cannon.js authors), unchanged, bundled into one file with rolldown; not part of the mod | `site/lib/three-cannon.js` | MIT (in the file's header) |
| The landing page's fonts: [Saira](https://github.com/Omnibus-Type/Saira) (Copyright 2020 The Saira Project Authors) and [Barlow](https://github.com/jpt/barlow) (Copyright 2017 The Barlow Project Authors), Latin subsets, unmodified; not part of the mod | `site/fonts/` | SIL OFL 1.1 (`site/fonts/OFL.txt`) |
| [Khronos OpenXR SDK](https://github.com/KhronosGroup/OpenXR-SDK) | `external/OpenXR-SDK` (submodule) | Apache-2.0 |
| [Moonshine Voice](https://github.com/moonshine-ai/moonshine) (Copyright (c) 2025 Useful Sensors, Inc. dba Moonshine AI): the prebuilt Windows library (its static libraries and the C API header `moonshine-c-api.h`) linked into `MEVR-Voice.dll` (`src/voice`, research/54), and its v2 streaming English speech-to-text models (`tiny`, `small`, `medium`, the int8 `.ort` files), loaded as data from `ASI\voice\models` | `external/moonshine-voice/` and `models/voice/` (both fetched by `tools/fetch-voice.ps1`, gitignored; its LICENSE copied beside the library) | MIT (section 1 of its LICENSE; the English and every streaming model are MIT, the legacy non-English models under its Community License are not used) |
| [OpenAL Soft](https://openal-soft.org) (Copyright (C) 1999-2007 by authors, and its contributors): the library, built unmodified from its source release `openal-soft-1.25.2.tar.bz2` (SHA-256 pinned in `tools/fetch-openal-soft.ps1`) as `soft_oal.dll`, loaded by the host from `ASI\audio` for the game's audio (`plugin/OpenAlSoft`, research/69 "Real 3D audio") | `external/openal-soft/` (built by `tools/fetch-openal-soft.ps1`, gitignored; the release package ships the DLL in `payload\audio`, its licence texts and the source tarball in `licenses\`) | LGPL-2.0-or-later (`COPYING`); parts under their own permissive terms (`LICENSE-pffft`, `BSD-3Clause`) |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) (Copyright (c) Microsoft Corporation): `onnxruntime.dll` as Moonshine Voice bundles it, deployed next to `MEVR-Voice.dll` | `external/moonshine-voice/lib/` (deployed to `ASI\voice`) | MIT |
| [llama.cpp](https://github.com/ggml-org/llama.cpp) (Copyright (c) 2023-2026 The ggml authors): its shared CPU build (`llama.dll`, the `ggml*.dll` backends) loaded by name at run time by `src/core/voice/Llm.cpp` for the voice orders' model tier, and its headers for the structs; its `libomp.dll` is LLVM's (Apache-2.0 with LLVM exception, `LICENSE-LLVM-OpenMP`) | `external/llama-cpp/` (fetched by `tools/fetch-voice.ps1 -Llm`, gitignored; deployed to `ASI\voice\llm`) | MIT (`external/llama-cpp/LICENSE`) |
| [Qwen3-0.6B](https://huggingface.co/Qwen/Qwen3-0.6B-GGUF) (Alibaba Cloud): the base of the model tier's fine-tune and the zero-shot baseline, loaded as data | `models/voice/llm/` (fetched, gitignored; never in the repository or the release package: optional content) | Apache-2.0 |
| [Legendary Explorer](https://github.com/ME3Tweaks/LegendaryExplorer) (ME3Tweaks): `LegendaryExplorerCore` and its dependencies, called by the cockpit packager, the skycab packager, the conversation scanner, the skeleton exporter and the rig tool and referenced by path at build and run time, never copied into the repository; its TOC hash is reimplemented in `Toc.cs`, and from there in MEVR Setup's TOC editor (`src/install/Toc.cpp`: the cockpit's and the moving bodies' package entries in `PCConsoleTOC.bin`). **In the release:** the rig tool's players' build (`payload\rig`, MEVR Setup's body builder, research/33 section 18) carries `LegendaryExplorerCore.dll` 6.5.0.6686 unmodified, as Legendary Explorer's nightly build ships it (its source: the repository linked here); the tool that links it is GPL-3.0 and its source is this repository's `tools/rig` | `tools/cockpit/package/`, `tools/cockpit/skycar/`, `tools/conversation-scan/`, `tools/motion/skeleton-export/`, `tools/rig/`, `src/install/Toc.cpp` (research/47, 59; tools/rig/README.md) | GPL-3.0 (`LICENSES/GPL-3.0-only.txt`, shipped as `licenses\GPL-3.0.txt` and `payload\rig\licenses\LegendaryExplorerCore-GPL-3.0.txt`) |
| The libraries the rig tool's players' build loads with Legendary Explorer's, unmodified, as its nightly build ships them (`payload\rig`): [Serilog](https://github.com/serilog/serilog) 4.3 (Serilog Contributors), [Newtonsoft.Json](https://github.com/JamesNK/Newtonsoft.Json) 13.0.4 (James Newton-King), [CommunityToolkit.Diagnostics and .HighPerformance](https://github.com/CommunityToolkit/dotnet) 8.4 (.NET Foundation and Contributors), [Microsoft.IO.RecyclableMemoryStream](https://github.com/microsoft/Microsoft.IO.RecyclableMemoryStream) 3.0.1 (Microsoft) | `payload\rig` (copied from Legendary Explorer's folder by `tools/rig/Rig.csproj -p:MevrPlayers=true`) | Serilog Apache-2.0 (`LICENSES/Apache-2.0.txt`); the others MIT (`LICENSES/Newtonsoft.Json-MIT.txt`, `CommunityToolkit-MIT.txt`, `RecyclableMemoryStream-MIT.txt`); shipped in `licenses\` as `rig-*.txt` |
| The [.NET runtime](https://github.com/dotnet/runtime) 10 (.NET Foundation and Contributors), self-contained in the rig tool's players' build (its own libraries trimmed by the SDK) | `payload\rig` | MIT, with its third-party notices (the runtime pack's `LICENSE.TXT` and `THIRD-PARTY-NOTICES.TXT`, shipped as `licenses\rig-dotnet-runtime-*.txt`) |
| Format knowledge, no code taken: [Trilogy Save Editor](https://github.com/KarlitosVII/trilogy-save-editor) (KarlitosVII), whose `src/save_data/mass_effect_1_le` structs and `src/unreal` (de)serializer document the Legendary Edition's ME1 save format (the zlib-chunked container, its CRC-32/BZIP2, the field order); our reader and writer are our own Python, read from it with `tools/fetch-references.ps1` into `reference/` | `tools/le1-save.py`, `tests/Le1SaveTests.py` (research/59 "The launcher") | MIT (ours; Trilogy Save Editor is CeCILL-2.1) |
| LE2 and LE3 format knowledge from [Trilogy Save Editor](https://github.com/KarlitosVII/trilogy-save-editor/tree/6451f23d1fba62358328dce4e87733970f36ebf1), KarlitosVII, pinned at `6451f23d1fba62358328dce4e87733970f36ebf1`: no upstream implementation copied into the Python adapter. The optional oracle generator stages unchanged upstream model/codec Git blobs privately, with its original CeCILL license texts; generated oracle binaries are not shipped with MEVR. | `tools/le2-save.py` (with its encoder, which `tools/le3-save.py` shares), `tools/le3-save.py`, `tests/Le2SaveTests.py`, `tests/Le3SaveTests.py`, `tools/qa-le2/`, `tools/qa-combos/` (the class pawns' names, `SFXGame.SFXPawn_Player<Class>[NonCombat]`, as its class pickers list them; the classes' powers come from the game's own packages through the power census), `tests/QaComboTests.py` | MIT (our adapter, wrappers and tests); CeCILL-2.1 (upstream oracle source) |
| [LExSDKv2](https://github.com/llamathings/LExSDKv2) | `external/LExSDKv2` (submodule: development builds only, for the reflection cross-check, and LE2/LE3, which aren't released) | None given (see its README). **Not in the players' build:** the release ASI is built with `MEVR_LE1_LESDK=OFF` and contains none of it (research/34); that build configures and builds without the submodule checked out |
| Prior art, no code taken: [LExSDKv2](https://github.com/llamathings/LExSDKv2) (llamathings and ME3Tweaks contributors) and TheFeckless' UE3 SDK generator, which showed that UE3 games can be driven through their own reflection. Our reflection layer is written from our own analysis of the engine (Ghidra and the engine's own reflection data, research/34); LExSDKv2's compiled offsets are used only as a run-time cross-check while both exist (`src/engine/ReflectCheck.cpp`) | `src/ue3/` | MIT (ours) |

[MassFPS (LE1)](https://www.nexusmods.com/masseffectlegendaryedition/mods/1731) by Aphar (Nexus mod
1731) was studied locally; its files aren't in the repository. Its author allows any use ("do
whatever you want", no credit required); we credit Aphar with thanks.

Runtime dependencies that are not distributed with ME VR Attempt: the user's OpenXR runtime and
Windows' `d3dcompiler_47.dll`. The ASI loader is our own `bink2w64.dll` (`src/loader`, installed by
MEVR-Setup), or ME3Tweaks' LEBinkProxy if Mod Manager installed it (used, never shipped).

**DLSS Super Resolution (optional, since 0.5.1).** The release ZIP's ASIs contain no NVIDIA code. The optional DLSS
download, which MEVR Setup fetches only when the player selects DLSS, is a release of its own since 0.5.5 (`dlss-<N>`,
`MEVR-DLSS.zip`):

- `MEVR-DLSS.dll`: the plugin the ASIs load, built with the NGX client from the
  [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS/tree/v310.9.16) (v310.9.16), under NVIDIA's RTX SDK licence, and with
  the fixed-foveation crop geometry and D3D11 compositor of
  [ClarkCheekyKent's CheekyFoveatedDLSS](https://github.com/ClarkCheekyKent/CheekyFoveatedDLSS/tree/v0.7.0) (GPL-3.0),
  which makes the plugin GPL-3.0 as a whole (`CheekyFoveatedDLSS-GPL-3.0.txt` beside it).
- `nvngx_dlss.dll`: NVIDIA's redistributable runtime from the same SDK, unmodified, with NVIDIA's licence text
  (`NVIDIA-RTX-SDK.txt`) beside it.

(0.5.1-0.5.4 shipped the same code inside per-game ASIs, `MEVR-<version>-DLSS-<game>.zip`, and the runtime in
`MEVR-<version>-DLSS-Runtime.zip`.) NVIDIA, DLSS and RTX are trademarks of NVIDIA Corporation. The SDK is not in the
repository: the DLSS release's build reads it from `reference/nvidia-dlss` (`tools/package-dlss.ps1`).

## The release package and the setup (research/33)

`MEVR-Setup.exe` (`tools/setup`), the install library (`src/install`) and the ASI loader (`src/loader`) are this
project's own code (MIT source files, except the TOC editor `src/install/Toc.*`, GPL-3.0-only because its name hash is
Legendary Explorer's, in the table above). The loader is new code: it contains no ME3Tweaks LEBinkProxy code (LEBinkProxy has no
licence and was only read for how it behaves). It forwards the game's Bink calls to RAD's DLL, which is never shipped:
the setup renames the player's own copy to `bink2w64_original.dll`.

The release ships nothing of anyone else's but the components in the table above (in the ASI, the loader, the setup, the
fonts folder and the rig tool's `payload\rig`). The rigged bodies it builds are made on the player's PC from their own
game files and never shipped; neither is Oodle (RAD's), which the rig tool loads from the player's game folder. Downloaded by the setup only when the player asks, never bundled:

| What | Where it comes from | License / terms |
|------|---------------------|-----------------|
| [Mass Effect Modder](https://github.com/MassEffectModder/MassEffectModder) (`MassEffectModderNoGui`), run as a separate program to install texture packs | its GitHub releases, after the player confirms | GPL-3.0 |
| Texture packs (ALOT for ME1, Improved Static Lighting, LEUITM...) | their own Nexus Mods pages, downloaded by the player | their authors' terms: no re-uploads |

`src/core/vr/StereoPoseTag.hpp` adapts the delayed per-eye position and held-source
pose/FOV behavior of Halcyon's LE1 renderer (`src/halcyon/le1/xr_session.cpp`),
shared by the LE2/LE3 SFR adapters. It is GPL-3.0-only, like the imported renderer.
