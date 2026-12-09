// SPDX-License-Identifier: MIT
// The game's screen-space vignette off in VR, on every game (the owner, 2026-12-08; research/78 "A moving head").
#pragma once

namespace mevr::game::game_vignette {

// Each tick, game thread; it acts once a second. While the host owns VR (`vrOn`), each new world, once drawn, gets
// SFXUberPostProcessEffect's EnableVignette false (the same class and switch on ME1, ME2 and ME3). The vignette is a
// flat-screen camera effect: it darkens each eye by its position on the image, centred on the image rather than where
// the eye looks (the PS VR2's eye images are off-centre), so near the edges the same place in the world is darkened
// differently in each eye, and the outer edge of each eye was about half as bright as its middle. Warped into the other
// eye by AFW it also lands in the wrong place.
void Tick(float deltaSeconds, bool vrOn);

} // namespace mevr::game::game_vignette
