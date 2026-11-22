<!-- SPDX-License-Identifier: MIT -->
# 77. DLSS 5 neural rendering in VR: can MEVR use it?

2026-11-21, desk research only (nothing run, nothing downloaded). The owner asked whether the Nexus mod
"DLSS5 neural rendering and or DLAA setup for LE1 LE2 LE3" (mod 3410, by f80h, v1.0.0, 2026-09-16) can work in VR.

## 1. Short answer

- **The Nexus mod as it is will not reach the headset.** It works on the desktop window's frame at Present.
  Our eyes leave that path earlier (section 3).
- **DLSS 5 neural rendering (DLSS-NR) in VR is possible.** Community tools already run it on VR headset images, but
  NVIDIA has published nothing official about stereo or VR.
- **For us it would be a real feature, not a drop-in.** It means a new stage in our eye-image pipeline: a private D3D12
  device, per-eye depth, motion vectors we build ourselves, and two evaluations a frame.
- **Four things are unknown and decide it:** the GPU cost at VR sizes, whether the two eyes agree, the licence, and
  whether the owner's RTX 4090 can run it officially.

## 2. What the Nexus mod is

It is a packaged ReShade setup plus files from the RenoDX Discord (`#dlss5-downloads`). The mod's own download is a
ReShade build with addon support, dropped into each game's `Binaries\Win64`. The rest the player fetches:
- `DLSS310.8.0-Streamline2.13.zip`;
- `renodx-dlss5.addon64`;
- for RTX 20/30/40 cards, a **"Patched DLSS-NR"** `nvngx_dlssnr.dll`.

In use, F6 toggles the effect and Home opens ReShade. The setup includes a character mask and a "UI correction",
and the depth input must not be reversed.

The author's figures: an RTX 5090 at "95 fps 4k" and a 3060 laptop at 11 fps at 1440p, both flat and both whole-game
numbers, not the effect's own cost.

The mechanism, from the DLSS5-Feeder projects (the "feeder" the mod's page refers to):
- ME LE has no DLSS, so a ReShade addon builds a synthetic DLAA "contract": the frame, ReShade's detected depth, and
  motion vectors estimated by optical flow in an effect (`DLSS5_Feed.fx`).
- It evaluates DLSS on a private D3D12 device.
- `renodx-dlss5` hooks that evaluation and writes the neural result back into the frame.

## 3. Why it doesn't reach our eyes

- **Halcyon takes each eye image before Present.** In Stereo 2 the frame is rendered once and the second eye replayed
  (`sharePass 5`). Each eye image goes through Halcyon's eye blit (`BlitTextureToEyeWithFill`: colour, FSR, dither)
  into the OpenXR swapchains inside the host's Present callback. ReShade's effects run on the game's swapchain at
  Present, which is the desktop mirror. **[verify]** the exact order against ReShade's Present hook. At best the
  mirror window would be processed, and at worst one eye of the frame only.
- **ReShade's depth heuristics see two scene renders a frame** (or one render plus our replay), so which depth it
  picks is unreliable.
- **Hook conflicts are untested.** ReShade as `dxgi.dll` or `d3d11.dll` sits under Halcyon's `d3d_capture` vtable
  patches and our draw recorder (`plugin/DrawReplay`). ReShade's own D3D11 hooks plus a second device are untried
  next to the one-Draw replay. **Setup:** it renames only a `dxgi.dll` marked "MELEVR", so it would leave ReShade's in
  place.
- **ME LE makes no motion vectors.** It has no TAA, and its velocity buffer belongs to motion blur, which we turn off
  in VR. The feeder's optical-flow estimate would be the only source, per eye.

## 4. DLSS-NR in VR elsewhere (all community work, all from the last few months)

| Project | Where it runs | Inputs | Eyes | Notes |
|---|---|---|---|---|
| [nr-bridge](https://github.com/lowpoplabs/nr-bridge) (MIT) | OpenXR API layer at `xrEndFrame`; OpenVR proxy | Colour plus motion vectors from head rotation only (translation treated as zero: "ghosting on very near objects") | Both eyes in one evaluation, or an atlas | D3D11 games through shared textures to its own D3D12 device; "model 5.3 ms at 1 pass" on an RTX 5060 Ti (resolution not given); refuses Turing; the model is never bundled |
| [Neural-VR](https://github.com/BerZerker96/Neural-VR) (GPL-3.0) | Post-process on the images sent to the headset | Not stated | Each eye, foveated | RTX 50 main model; RTX 20-40 a "patched model"; no NVIDIA files included |
| [VDXR experimental DLSS-NR](https://github.com/mbucchia/VirtualDesktop-OpenXR/wiki/Experimental-DLSS%E2%80%90NR-Build) | Inside Virtual Desktop's OpenXR runtime | Depth if the app submits it; no motion vectors | Not stated | Any OpenXR app, "including D3D11"; "UNSUPPORTED EXPERIMENTAL"; works on RTX 40; unsigned DLL |
| [uevr-dlss5](https://github.com/eregnier/uevr-dlss5) (MIT) | In the engine through UEVR and OptiScaler, before upscaling; UI composited after | Engine buffers | Not stated | D3D12/Vulkan only; claims (not measurements) of 8-15 ms after upscaling for 4K stereo, 0.7-1.6 ms before it on a 4090/5090 |
| [ACE VR fix](https://github.com/robert896r1/assetto-corsa-evo-dlss5-vr-fix) (MIT) | ReShade at the game's own DLSS call | The game's own DLSS inputs | One evaluation per eye, each eye given its own output | D3D12; older builds did the left eye only |

**NVIDIA itself** describes DLSS 5 as a final stage on the finished frame, fed with colour and motion vectors,
"one-frame-in, one-frame-out" and deterministic. It runs on RTX 50 at up to 4K and integrates through Streamline.
Developers get model selection, Structure and Tone intensity, and semantic and engine masks.
- It says nothing about VR or stereo.
- Two developer-forum requests for custom-engine SDK access have no answer: the files are missing from Streamline
  2.14.1, and a thread asks "native Direct3D 11?". Custom-engine access is unclear.

## 5. What a native MEVR integration would be

If we did it, it belongs in the one eye-image pipeline (research/27 section 9: `plugin/EyeCopy` on the sequels;
LE1's blit seams), not in an injector:

1. **Where:** before FSR, at the render size (0.85 of the eye by default). That is about 28% fewer pixels than the
   swapchain and far less than a post-submit layer. The eye images in gameplay carry no UI (the HUD panel takes it,
   mode 2), so no UI mask is needed there. The cinema screen and flat panels are not projection layers and would be
   left alone.
2. **Device:** the game's D3D11 device is SINGLETHREADED. We would make a private D3D12 device and share each eye's
   colour, depth and our motion vectors with it through shared textures and fences, as nr-bridge and the feeder do.
   **[verify]** that the game's device exposes `ID3D11Device5` / `ID3D11DeviceContext4` for shared fences, else a
   keyed mutex. All work stays on the render thread inside the Present callback.
3. **Inputs we can make well:**
   - each eye's depth (from its scene render; under `sharePass 5` the replayed eye's needs care);
   - camera motion vectors per eye from depth and each eye's current and previous view-projection. We already have
     these matrices exactly (`core/vr/MetricStereo`, `core/vr/ScreenMatrix`), so head translation is right, unlike
     nr-bridge's rotation-only vectors. That matters most for the hands and gun, our nearest pixels.
   - **Missing:** moving characters' and skinned meshes' own motion. UE3 has no velocity pass outside motion blur,
     so they would smear or ghost.
4. **Eyes:** one feature instance per eye, each with its own history. A reset on cuts, loads, recentres and our
   dips (TransitionFade).
5. **The model:** never shipped. The player supplies NVIDIA's `nvngx_dlssnr.dll`; we would load it only if present,
   and stand down otherwise.
6. **Settings:** off by default and experimental (Display > Advanced), with the intensities exposed. Log
   `neural render:`; snapshots before and after.

## 6. The questions that decide it, and how we would measure each

1. **GPU cost at VR sizes.** At 90 Hz the budget is 11.1 ms. Eden Prime's heavy cell already takes 4.9-8.4 ms of GPU
   (research/22, 35). Two evaluations at about 2400x2450 each are roughly 1.4 times one 4K frame of pixels.
   - nr-bridge's 5.3 ms for one pass on a 5060 Ti suggests several ms even on a 4090.
   - **Measure:** `perf-probe` GPU timestamps around the stage, at the heavy cell, under a replay.
2. **Do the eyes agree?** A generative model given two slightly different images can add different detail to each
   (skin, "structure"), which reads as shimmer or rivalry in a headset. Nobody has published on this.
   - **Measure:** reproject one eye onto the other by depth and compare (`tools/stereo-check.py`, `eye-diff`),
     with NR on and off.
3. **Temporal stability under head motion,** with our motion vectors against none: a replayed look recording
   (`make-look-recording.py`), frame-to-frame difference.
4. **Hardware:** officially RTX 50. The owner's RTX 4090 needs the community "patched" NVIDIA DLL, a modified NVIDIA
   binary that we can't ship, recommend to players, or rely on for a release.
5. **Licence:** the model's terms, the NGX and Streamline headers' terms, and how they sit next to a GPL-3.0 project
   **[verify]**; research/22 already flagged this for DLSS in general. Official SDK access for a mod is unclear
   (section 4).
6. **Look:** it changes the game's art (skin, lighting tone). Whether players want that over BioWare's look is the
   owner's call, as with the HDR verdict in research/27 section 7d.

## 7. Recommendation

1. **Don't install the Nexus mod over MEVR.** It would at best change the desktop mirror and adds untested hooks
   under Halcyon's.
2. **The cheapest real look is an OpenXR layer on the owner's machine:** nr-bridge, or Virtual Desktop's experimental
   build when playing over VD. It needs no code from us.
   - It shows what NR looks like in our headset images, and what it costs at swapchain size.
   - It would ghost on the hands and gun (no depth or translation), so it understates what a native stage could do.
   - Their downloads, and the model from the RenoDX Discord, are the owner's to fetch.
3. **Only if the owner likes the look:** a one-lane spike of section 5, development builds only.
   - The model is the player's own file.
   - Judged by the four measurements of section 6, with ME1 first (its eye blit) and then the sequels through
     EyeCopy.
4. **No release before NVIDIA's terms for custom engines and D3D11 are clear,** and no reliance on the patched model.
5. **The native stage's blocker list and groundwork:** [research/82](82-dlss-nr-native.md) (2026-11-21: no legitimate path yet;
   NVIDIA's SDK is not public, and a custom identity is refused).

## Sources

- The mod's page: https://www.nexusmods.com/masseffectlegendaryedition/mods/3410 (read 2026-11-21)
- DLSS5-Feeder (one fork): https://github.com/Aryoksini/DLSS5-Feeder; DLSS 5 Bridge: https://github.com/NIGos/dlss5-bridge
- The VR projects in section 4's table (links there).
- NVIDIA: https://nvidianews.nvidia.com/news/nvidia-dlss-5-delivers-ai-powered-breakthrough-in-visual-fidelity-for-games,
  https://developer.nvidia.com/blog/whats-new-for-game-developers-dlss-5-with-3d-guided-neural-rendering-nvidia-ace-updates-and-new-rtx-kit-capabilities,
  https://research.nvidia.com/labs/adlr/DLSS5/
- Developer forum, SDK access: https://forums.developer.nvidia.com/t/official-dlss-5-neural-rendering-sdk-access-for-mgen-vr-native-d3d12/388149,
  https://forums.developer.nvidia.com/t/dlss-5-neural-rendering-sdk-access-for-a-custom-windows-engine/384226
