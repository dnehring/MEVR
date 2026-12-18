// SPDX-License-Identifier: MIT
// The game's depth of field, bloom and film grain off in VR, on every game (the owner, 2026-12-10: the skycab chase looked blurry,
// "for VR it's not helpful"; 2026-12-12: conversation-camera depth blur and film grain behind ME1's vendor shop).
#pragma once

#include <string>

namespace mevr::game::lens_effects {

// Registers ProcessEvent post-handlers on camera-mode ModifyPostProcessSettings functions (conversation camera, sniper/tight
// aim, zoom, camera transitions) before the hook installs, so per-frame camera overrides never re-inject depth blur, bloom,
// vignette or film grain behind VR play or vendor shops opened from conversations. Game thread.
void TryStartup();

// Each tick, game thread. Clears film grain on active SFXUberPostProcessEffect chains immediately (ME1's TouchPlayerPostProcessChain
// rebuilds the chain on conversation/shop transitions), and once a second zeroes DOF_MaxNearBlurAmount, DOF_MaxFarBlurAmount and
// Bloom_Scale in WorldInfo.DefaultPostProcessSettings, every PostProcessVolume's Settings, and LocalPlayer post-process overrides.
// Depth of field blurs whatever lies off a flat camera's focus, bloom spreads a glow, and film grain shimmers differently per eye.
// The amounts, not the engine's switch: `scale set DepthOfField False` picks the uber post-process permutation without tonemapping
// on ME2 and ME3 (gotchas/depth-of-field-off-drops-tonemapping), so the picture would lose its grade. The same layout on all three
// games (ReflectCheck's CheckLensEffects). `[Display] depthOfField = 1` / `bloom = 1` / `filmGrain = 1` keep the game's. Log `lens:`.
void Tick(float deltaSeconds, bool vrOn);

// Restores modified post-process settings on hot-reload unload (`!exiting`) and clears cached handles/state.
void Shutdown(bool exiting = false);

// `mevr lens off|game|settings|status` (game thread): off or the game's whatever the settings say (the test loop's A/B, at
// once), back to the settings, or what the last pass found.
std::string Console(std::string const& sub);

} // namespace mevr::game::lens_effects
