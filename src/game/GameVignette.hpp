// SPDX-License-Identifier: MIT
// The game's screen-space vignette off in VR, on every game (the owner, 2026-12-08; research/78 "A moving head").
#pragma once

namespace mevr::game::game_vignette {

// Each tick, game thread. While the host owns VR (`vrOn`), keeps SFXUberPostProcessEffect's EnableVignette false on the
// active post-process chains (Engine.DefaultPostProcess, LocalPlayer.PlayerPostProcess, LocalPlayer.PlayerPostProcessChains)
// through our reflection layer (ME1, ME2 and ME3 share the class and fields): ME1's post-process chain assembly
// (TouchPlayerPostProcessChain) forces EnableVignette back on whenever it rebuilds PlayerPostProcess after level load or
// transitions (caught on BIOA_UNC20, 2026-12-11). Once per world, once drawn, it also sends `set SFXUberPostProcessEffect
// EnableVignette False` for the class default and any unattached chains. The vignette is a flat-screen camera effect: it
// darkens each eye by its position on the image, centred on the image rather than where the eye looks (the headset's eye
// images are off-centre), so near the edges the same place in the world is darkened differently in each eye, and the outer
// edge of each eye was about half as bright as its middle. Warped into the other eye by AFW it also lands in the wrong place.
void Tick(float deltaSeconds, bool vrOn);
void Shutdown();

} // namespace mevr::game::game_vignette
