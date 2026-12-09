// SPDX-License-Identifier: MIT
// ME2's screen-space vignette off while the moving hybrid warps one eye into the other (research/78 "A moving head").
#pragma once

namespace mevr::game::afw_vignette {

// Each tick, game thread; it acts once a second. Only ME2 in a developer build with MEVR_EXPERIMENTAL_AFW, with [Stereo]
// alternateFrameWarp set (1-5, read once, as the renderer reads it at attach): each new world, once drawn, gets
// SFXUberPostProcessEffect's EnableVignette false. The vignette darkens each eye by its screen position. Warped into the
// other eye, the source eye's darkening landed at the wrong place, and the outer third of the warped eye, drawn from that
// eye's own last frame, met it at a visible step. Elsewhere, and in the players' build, it does nothing.
void Tick(float deltaSeconds);

} // namespace mevr::game::afw_vignette
