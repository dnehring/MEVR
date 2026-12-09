<!-- SPDX-License-Identifier: MIT -->
# DLSS Super Resolution in Mass Effect Legendary Edition

1. Extract the MEVR release ZIP. Open the extracted `MEVR-Setup.exe` and choose **Install**.
2. Select the games you want to install. Under **What goes in**, turn on **DLSS Super Resolution** for each of those games that should have it. Click **Install**. Setup downloads and verifies the matching renderer and menu for each selected game. It downloads the NVIDIA runtime once and reuses it for other games.
3. Launch the game with your headset connected. In ME1 use a saved Stereo 2 profile with automatic game resolution. In ME2 and ME3 use life-size stereo with per-eye frusta. Open **Display → Image quality**, select **Full eye** and choose **Quality**. **Restart required** shows the saved preset and game resolution. Save your game, then choose **Restart game** and confirm, or quit and relaunch manually. After a reconstructed pair reaches the eye copies, the menu reports the preset used in gameplay.

The component is optional and starts off on a fresh install. It requires a GeForce RTX GPU and a driver that supports DLSS Super Resolution. Builds that include CheekyFoveatedDLSS also offer **Fixed foveated**.

For a local development build, use `tools/play-latest.ps1 -Games LE1 -Dlss -NoInstall`. It uses the NVIDIA SDK in
`reference/nvidia-dlss` and includes fixed foveation when `reference/cheeky-dlss` is present. Keep `-Dlss` when updating that
game with `play-latest`. The NGX and ordinary builds use separate build directories.

In ME2 and ME3, enabling DLSS uses the game's configured render resolution as the full-resolution target. DLAA renders at 100% of that target. Quality uses about two-thirds in each dimension, Performance one-half and Ultra Performance one-third. The settings menu shows the current game input and the full-resolution target. To change that target, select a different **Render resolution** in Display. The OpenXR eye images are made at that full-resolution target, the size DLSS reconstructs to, so the DLSS result goes into the eyes unscaled. (Before 2026-12-08 they were made at the headset's recommended width, and a 5232 × 2944 result was squeezed into 2688 × 1512 eyes; research/78.) Without a stored target the eyes, and the reconstruction, follow the headset's recommended size, which the OpenXR runtime controls. ME1 derives its presets from the headset recommendation. Choose your settings, then restart to apply them.

Both sequels align the upscaling presets to eight pixels and respect each game's minimum input size. Conversations presented on the cinema screen keep the cinema rendering path.

The **Render resolution** slider in Display sets that full-resolution target as a percentage of the headset's own eye size, from 50% to 120% in steps of 5. With DLSS on, the DLSS preset then scales the game's input down from it. 0.5.2's **Maximum resolution per eye** row and its 3200-pixel ceiling were removed on 2026-12-06: the slider is the one size control, and only Direct3D 11's largest texture side (16384 pixels) still bounds the target.

To stop using SR, select **Off** and restart. ME2 and ME3 restore the saved full-resolution target. ME1 keeps the last input resolution. To remove the component, close the game, open the extracted Setup, turn the component off and click **Install** again. **Repair** in the extracted Setup restores missing or changed files using the verified download cache when available. Updates keep your per-game DLSS selection and download the matching renderer for the new release.

## Experimental DLSS 5 Neural Rendering on RTX 50 Series

1. On a GeForce RTX 50-series PC with a current NVIDIA driver, turn on **DLSS 5 Neural Rendering** for the games you want in the extracted MEVR Setup package and click **Install**. The initial download is about 530 MiB. Setup verifies the NVIDIA archive and runtime, then reuses the verified runtime for other games and repairs. Install manages Cheeky's files and OpenXR layer inside each game's ASI folder.
2. After entering VR, open **Display → Image quality → DLSS 5 Neural Rendering** and choose **On**. Neural Rendering starts off. The settings show when the OpenXR layer evaluated both eyes and report a reason when it cannot. The experimental path covers stereo projection gameplay. The MEVR cinema screen uses a separate compositor layer.
3. To remove the component, close the game, turn off its Setup option, and click **Install**. You can keep using Super Resolution or DLAA independently. In-game **Off** pauses Neural Rendering and keeps the optional files available for the next session.

Open **Neural Rendering tuning** to set **1–3 model passes**, the shared **Default**, **A (Original)** or **B (Faster)** preset, full-eye or foveated coverage, and the automatic skin mask. Pass 1 offers **Standard**, **Natural** and **Cinematic** styles, plus intensity, local structure and local tone. Passes 2 and 3 can follow Pass 1 or save their own values for those four controls. The model preset, coverage and skin settings are shared. Cheeky saves these settings per game and applies them during the session. Each additional pass can cost one more evaluation for each eye.

The pass count is the requested count. The menu's eye status reports successful evaluation, and Cheeky's runtime log reports actual versus requested passes when it records `DLSS-NR active` for an eye. This helps distinguish a three-pass setting from a frame that completed fewer passes. [Cheeky model-pass behavior](https://github.com/ClarkCheekyKent/CheekyFoveatedDLSS/blob/v0.7.0/USAGE.md#experimental-dlss-nr-support)

Maintainers can include the option with `tools/package-release.ps1 -NeuralRendering`. The package builds only the runtime and the OpenXR layer from [pinned Cheeky v0.7.0 source](https://github.com/ClarkCheekyKent/CheekyFoveatedDLSS/tree/02545c5e2c30a84e207d119e50aab09a96a102db). Setup downloads the model from [NVIDIA's RTX Remix 1.6.1 release](https://github.com/NVIDIAGameWorks/rtx-remix/releases/tag/remix-1.6.1). The player package needs neither a separate Cheeky installer nor a system-wide OpenXR layer entry. Validate both-eye output on an RTX 50-series headset before enabling this option in the standard release.
