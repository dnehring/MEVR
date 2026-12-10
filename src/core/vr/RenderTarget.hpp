// SPDX-License-Identifier: MIT
#pragma once

// The sequels' render target (ME2, ME3: the renderer's [VR] RenderW/RenderH, the backbuffer both eyes render at), from the
// headset as ME1's (the owner, 2026-11-18: "Follows headset like me1"; docs/trilogy-plan.md "Answered 2026-11-18").
//
// In mode 2 every game renders each eye's own field into the whole target (ME1's sfr2ResX/Y, the sequels' backbuffer: the
// projection layer's image rect is the whole image at that eye's FOV), so 0.85 of the runtime's recommended eye size covers
// what ME1's covers; only the engine's constraints on the target differ (`Shape`). ME1's own rule is core/vr/MenuSettings'
// HeadsetSize / FirstStartSize (even sides, the exact recommendation for "headset"); this file is compiled only where the
// sequels' hosts, the tests and the menu preview need it, so ME1's binaries are unchanged by it.

#include "core/vr/MenuSettings.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace mevr::vr::render_target {

using Size = menu_settings::Size;

// The sequels' per-eye safety limit: D3D11's largest texture side (D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION). 0.5.2's 3200 px
// ceiling and its menu row ([Display] maxEyeDimension) are gone (the owner, 2026-12-06: the resolution slider replaces
// them and the ceiling is disregarded); the renderers' seams keep this bound, which only a size D3D would refuse reaches.
inline constexpr unsigned kMaxEyeDimension = 16384;

inline unsigned EyeDimensionLimit(unsigned requested) {
    return requested >= 1024 && requested <= kMaxEyeDimension ? requested / 8 * 8 : kMaxEyeDimension;
}

// Fit into a square limit while retaining the requested aspect ratio.
inline Size LimitEyeSize(Size size, unsigned limit) {
    int const largest = std::max(size.width, size.height);
    limit = EyeDimensionLimit(limit);
    if (size.width <= 0 || size.height <= 0 || largest <= static_cast<int>(limit)) return size;
    auto const fit = [limit, largest](int dimension) {
        return std::max(8, static_cast<int>((static_cast<long long>(dimension) * limit / largest) / 8 * 8));
    };
    return {fit(size.width), fit(size.height)};
}

struct Shape {
    int multiple = 8;      // each side a multiple of this (ME3's scene targets are allocated in multiples of 8, and a
                           // backbuffer of any other width never matched them: research/le3-flares-and-window.md section 3)
    float minAspect = 0.0f;  // > 0: a narrower frame loses part of the game (ME2 draws no HUD at all on a near-square
                             // backbuffer: 30 UI draws in 4 s at 1624x1656 against 13,710 at 2208x1656 and 14,910 at
                             // 2944x1656, lane AU4 2026-11-18), so a narrower target is widened to this width:height at the
                             // chip's height (no axis below what the chip asks)
};

// The nearest multiple of `multiple` (at least one multiple).
int RoundToMultiple(float value, int multiple);
// A headset key (the slider's: "headset", "headset85", ... menu_settings::HeadsetScale) at that shape; {0, 0} for an
// unknown key or no recommendation yet.
Size HeadsetSize(Shape shape, std::string_view key, int recommendedWidth, int recommendedHeight);
// Game render size for an SR preset relative to the player's full-resolution baseline.
Size DlssInputSize(Shape shape, std::string_view key, Size base);
// Largest game-shaped DLSS output within the recommended eye, aligned for scene depth capture.
inline Size DlssOutputSize(Shape shape, int recommendedWidth, int recommendedHeight) {
    if (recommendedWidth <= 0 || recommendedHeight <= 0) return {};
    int const m = std::max(shape.multiple, 1);
    int const width = recommendedWidth / m * m;
    int height = recommendedHeight;
    if (shape.minAspect > 0) height = std::min(height, static_cast<int>(width / shape.minAspect));
    return {width, height / m * m};
}
// The eye images' size under DLSS Super Resolution (MevrSeams::EyeImageSize): what DLSS is set to make
// (plugin/DepthLayer's PrepareSr), so its output goes into the eyes as it is. DLAA: the game's own picture size; a saved
// baseline ([Stereo] dlssBaseWidth/Height): that size; else the largest game-shaped size within the recommended eye. Until
// 2026-12-08 the eyes were always the last, so DLAA's 5232 x 2944 was squeezed into 2688 x 1512 eyes on Virtual Desktop's
// Quest 3 and looked soft (research/78).
// A picture larger than that last size on either side (no baseline saved: [Stereo] dlssSr set without the menu's tier, which
// sizes the render) is made at its own size, as DLAA: DLSS takes no input larger than its output, and refused, it fell back
// to plain eye copies for the session (ME3's 3072 x 2216 against a 2304 x 2352 eye, research/78-afw-trilogy-feasibility 10.2).
inline Size DlssEyeSize(Shape shape, bool dlaa, Size base, Size source, int recommendedWidth, int recommendedHeight) {
    bool const picture = source.width > 0 && source.height > 0;
    if (dlaa && picture) return source;
    if (!dlaa && base.width > 0 && base.height > 0) return base;
    Size const headset = DlssOutputSize(shape, recommendedWidth, recommendedHeight);
    if (picture && (source.width > headset.width || source.height > headset.height)) return source;
    return headset;
}
// True when DlssEyeSize gives the picture's own size only because no baseline fits it (the case above).
inline bool DlssEyeAtPictureSize(Shape shape, bool dlaa, Size base, Size source, int recommendedWidth, int recommendedHeight) {
    if (dlaa || (base.width > 0 && base.height > 0) || source.width <= 0 || source.height <= 0) return false;
    Size const headset = DlssOutputSize(shape, recommendedWidth, recommendedHeight);
    return source.width > headset.width || source.height > headset.height;
}
// The slider step a target is (the sequels have no ladder), else "".
std::string ResolutionChoice(Shape shape, int width, int height, int recommendedWidth, int recommendedHeight);
// The row's line, as menu_settings::HeadsetSizesText, with this shape's size at 100%.
std::string HeadsetSizesText(Shape shape, int recommendedWidth, int recommendedHeight);
// The first VR start: 0.85 of the eye at this shape (FSR, on by default, scales it up to the eye), once (`alreadySet`: done
// before); {0, 0} when there is nothing to do (done, no recommendation yet, or the target is that size already). No setup's
// stand-in to wait for: the sequels' renderer ships a fixed size (ME2 4096x2304, ME3 3072x2216) that this replaces from the
// next launch.
Size FirstStartSize(Shape shape, bool alreadySet, Size current, int recommendedWidth, int recommendedHeight);

} // namespace mevr::vr::render_target
