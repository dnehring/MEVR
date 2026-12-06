<!-- SPDX-License-Identifier: MIT -->
# DLSS Super Resolution in Mass Effect Legendary Edition

1. Extract the MEVR release ZIP. Open the extracted `MEVR-Setup.exe` and choose **Install**.
2. Select the games you want to install. Under **What goes in**, turn on **DLSS Super Resolution** for each of those games that should have it. Click **Install**. Setup downloads and verifies the matching renderer and menu for each selected game. It downloads the NVIDIA runtime once and reuses it for other games.
3. Launch the game with your headset connected. In ME1 use a saved Stereo 2 profile with automatic game resolution. In ME2 and ME3 use life-size stereo with per-eye frusta. Open **Display → Image quality**, select **Full eye** and choose **Quality**. **Restart required** shows the saved preset and game resolution. Save your game, then choose **Restart game** and confirm, or quit and relaunch manually. After a reconstructed pair reaches the eye copies, the menu reports the preset used in gameplay.

The component is optional and starts off on a fresh install. It requires a GeForce RTX GPU and a driver that supports DLSS Super Resolution. Builds that include CheekyFoveatedDLSS also offer **Fixed foveated**. This package provides Super Resolution. The separate DLSS Neural Rendering feature is outside its scope.

For a local development build, use `tools/play-latest.ps1 -Games LE1 -Dlss -NoInstall`. It uses the NVIDIA SDK in
`reference/nvidia-dlss` and includes fixed foveation when `reference/cheeky-dlss` is present. Keep `-Dlss` when updating that
game with `play-latest`. The NGX and ordinary builds use separate build directories.

Changing the DLSS preset also sets the game's input resolution. Quality uses about two-thirds of the headset target in each dimension, Performance one-half, Ultra Performance one-third and DLAA the full target. ME2 fits a widescreen image within the headset target to preserve the HUD. Both sequels align the game resolution to eight pixels and respect the minimum resolution their renderers accept. Conversations presented on the cinema screen keep the cinema rendering path. Choose the mode and preset together, then exit and relaunch the game once.

To stop using SR, select **Off**. The game keeps the last input resolution. Choose a different render resolution if desired, then restart. To remove the component, close the game, open the extracted Setup, turn the component off and click **Install** again. **Repair** in the extracted Setup restores missing or changed files using the verified download cache when available. Updates keep your per-game DLSS selection and download the matching renderer for the new release.
