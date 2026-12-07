<!-- SPDX-License-Identifier: MIT -->
# DLSS Super Resolution in Mass Effect Legendary Edition

1. Extract the MEVR release ZIP. Open the extracted `MEVR-Setup.exe` and choose **Install**.
2. Select the games you want to install. Under **What goes in**, turn on **DLSS Super Resolution** for each of those games that should have it. Click **Install**. Setup downloads and verifies the matching renderer and menu for each selected game. It downloads the NVIDIA runtime once and reuses it for other games.
3. Launch the game with your headset connected. In ME1 use a saved Stereo 2 profile with automatic game resolution. In ME2 and ME3 use life-size stereo with per-eye frusta. Open **Display → Image quality**, select **Full eye** and choose **Quality**. **Restart required** shows the saved preset and game resolution. Save your game, then choose **Restart game** and confirm, or quit and relaunch manually. After a reconstructed pair reaches the eye copies, the menu reports the preset used in gameplay.

The component is optional and starts off on a fresh install. It requires a GeForce RTX GPU and a driver that supports DLSS Super Resolution. Builds that include CheekyFoveatedDLSS also offer **Fixed foveated**. This package provides Super Resolution. The separate DLSS Neural Rendering feature is outside its scope.

For a local development build, use `tools/play-latest.ps1 -Games LE1 -Dlss -NoInstall`. It uses the NVIDIA SDK in
`reference/nvidia-dlss` and includes fixed foveation when `reference/cheeky-dlss` is present. Keep `-Dlss` when updating that
game with `play-latest`. The NGX and ordinary builds use separate build directories.

In ME2 and ME3, enabling DLSS uses the game's configured render resolution as the full-resolution target. DLAA renders at 100% of that target. Quality uses about two-thirds in each dimension, Performance one-half and Ultra Performance one-third. The settings menu shows the current game input and the full-resolution target. To change that target, select a different **Render resolution** in Display. The eye copy fits the DLSS result to the OpenXR eye image. The OpenXR runtime controls its recommended size. ME1 derives its presets from the headset recommendation. Choose your settings, then restart to apply them.

Both sequels align the upscaling presets to eight pixels and respect each game's minimum input size. Conversations presented on the cinema screen keep the cinema rendering path.

The **Render resolution** slider in Display sets that full-resolution target as a percentage of the headset's own eye size, from 50% to 120% in steps of 5. With DLSS on, the DLSS preset then scales the game's input down from it. 0.5.2's **Maximum resolution per eye** row and its 3200-pixel ceiling were removed on 2026-12-06: the slider is the one size control, and only Direct3D 11's largest texture side (16384 pixels) still bounds the target.

To stop using SR, select **Off** and restart. ME2 and ME3 restore the saved full-resolution target. ME1 keeps the last input resolution. To remove the component, close the game, open the extracted Setup, turn the component off and click **Install** again. **Repair** in the extracted Setup restores missing or changed files using the verified download cache when available. Updates keep your per-game DLSS selection and download the matching renderer for the new release.
