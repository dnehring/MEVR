// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <cmath>

struct ID3D11Texture2D;
namespace mevr::host::testloop {
void OnAfwForegroundSource(ID3D11Texture2D* source) noexcept;
void OnAfwReferenceSource(ID3D11Texture2D* source) noexcept;
}

namespace mevr::host::alternate_eye {
// 0/1 render a single eye. 2/3 also draw the opposite eye with a short far plane.
inline std::atomic<int> nextDrawEye{-1};
inline constexpr int kForegroundPair = 2;
// Mode 5 (research/78 "A moving head"): the drawing thread takes the eye opposite its own last one. A request answers the
// frame the render thread just saw, and the game thread has drawn the next one already, so an eye from the request alone
// alternates 0,0,1,1 on a pipelined frame.
inline constexpr int kAlternate = 4;
inline constexpr float kForegroundFar = 125.0f; // 1.25 metres at the metric stereo scale
inline std::atomic<bool> cullDistantInstances{false};
inline std::atomic<unsigned long long> distantInstancesCulled{0};
// research/78 "Effects that write no depth" (2026-12-09): the hybrid's near render starts on a black scene colour, so what it
// draws past its own geometry (a glow, the flames an ammo power hangs on the gun, a hologram: translucency writes no depth)
// can be told from the background it would otherwise draw over (the other render's stale colour). Set by the renderer with
// each grant of mode 5 under [Stereo] alternateFrameWarpEffects; the render levers clear before the near render's base pass.
inline std::atomic<bool> clearNearColour{false};
inline std::atomic<unsigned long long> nearColourClears{0};
// This frame's near render began on black (render thread: written by its render, read by the warp in the same Present).
inline std::atomic<bool> nearColourCleared{false};

struct HorizontalWindow { float left{}, right{}; };

// A positive fraction widens the frustum, a negative fraction insets the image.
inline HorizontalWindow AdjustHorizontalWindow(HorizontalWindow window, float fraction) noexcept {
    const float extra = (window.right - window.left) * fraction;
    return {window.left - extra, window.right + extra};
}

inline bool IsForegroundProjection(float a, float b) noexcept {
    return a > 1.01f && std::abs(b / (1.0f - a) - kForegroundFar) < 0.05f;
}

inline float ForegroundCullDistance(float const (&p)[16]) noexcept {
    if (!(std::abs(p[11] - 1.0f) < 0.001f && p[15] == 0.0f && p[0] > 0.1f && p[5] > 0.1f &&
          IsForegroundProjection(p[10] / p[11], p[14]))) return 0;
    // Enclose the clipped view in a sphere, including its far corners. The existing instance
    // radius and a margin for the eye offset are added before rejecting a visible instance.
    const float x = (1 + std::abs(p[8])) / p[0];
    const float y = (1 + std::abs(p[9])) / p[5];
    return kForegroundFar * std::sqrt(1 + x * x + y * y) + 12.0f;
}

struct FrameEvidence {
    int actualEye = -1;
    int engineRenders = 0;
    bool nativeForeground = false;
};
inline thread_local FrameEvidence frameEvidence;
} // namespace mevr::host::alternate_eye
