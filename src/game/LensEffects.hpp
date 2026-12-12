// SPDX-License-Identifier: MIT
// The game's depth of field and bloom off in VR, on every game (the owner, 2026-12-10: the skycab chase looked blurry,
// "for VR it's not helpful").
#pragma once

#include <string>

namespace mevr::game::lens_effects {

// Each tick, game thread; it acts once a second. While the host owns VR (`vrOn`), the world's post-process settings
// (WorldInfo.DefaultPostProcessSettings and every PostProcessVolume's Settings, from WorldInfo.HighestPriorityPostProcessVolume
// down its NextLowerPriorityVolume list) get DOF_MaxNearBlurAmount and DOF_MaxFarBlurAmount 0 (no depth of field) and
// Bloom_Scale 0 (no bloom). Depth of field blurs whatever lies off the flat camera's focus, which in a headset reads as a
// soft level; bloom spreads a glow over each eye's picture. The amounts, not the engine's switch: `scale set DepthOfField
// False` picks the uber post-process permutation without tonemapping on ME2 and ME3 (gotchas/depth-of-field-off-drops-
// tonemapping), so the picture would lose its grade. The same struct layout on the three games (ReflectCheck's
// CheckLensEffects). `[Display] depthOfField = 1` / `bloom = 1` keep the game's (its values are written back). Log `lens:`.
void Tick(float deltaSeconds, bool vrOn);

// `mevr lens off|game|settings|status` (game thread): off or the game's whatever the settings say (the test loop's A/B, at
// once), back to the settings, or what the last pass found.
std::string Console(std::string const& sub);

} // namespace mevr::game::lens_effects
