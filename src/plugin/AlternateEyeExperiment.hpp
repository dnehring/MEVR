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
// AFW in-engine pre-translucency HDR opaque warp: Pass 0 snapshots pure-opaque linear HDR SceneColor+SceneDepth before
// RenderFog; Pass 1 admits distant translucent/distortion/SceneColor primitives, hardware-clips >1.25 m opaque geometry in
// BasePass, then injects warped opaque HDR + unified full-range SceneDepth and restores Pass 1's full far plane right before
// RenderFog/RenderDistortion/RenderTranslucency/UberPostProcess.
inline std::atomic<bool> inEngineWarp{false};         // requested by controller (mode 5 + [Stereo] alternateFrameWarpInEngine)
inline std::atomic<bool> inEngineHooksReady{false};   // set by RenderLevers once pre-translucency hooks installed
inline std::atomic<bool> inEngineDebugView{false};    // [Stereo] alternateFrameWarpDebug mirror for RenderLevers
inline std::atomic<bool> inEngineWarpedThisFrame{false}; // set by Pass 1 Hook B; consumed/cleared by AlternateEyeController
inline std::atomic<int> inEngineActualEye{-1};           // full eye (0/1) that Pass 0 rendered when inEngineWarpedThisFrame is true
inline std::atomic<bool> inEngineHistoryUsed{false};     // whether Pass 1 Hook B used pure-opaque HDR history this frame
inline std::atomic<unsigned long long> inEngineWarps{0}; // telemetry: total Pass 1 in-engine warps succeeded
inline std::atomic<unsigned long long> inEngineAdmittedInstances{0}; // telemetry: distant translucent/distortion instances admitted
inline std::atomic<unsigned long long> inEngineFallbacks{0};         // telemetry: Pass 1 Hook B could not inject (fell back)

struct HorizontalWindow { float left{}, right{}; };

// A positive fraction widens the frustum, a negative fraction insets the image.
inline HorizontalWindow AdjustHorizontalWindow(HorizontalWindow window, float fraction) noexcept {
    const float extra = (window.right - window.left) * fraction;
    return {window.left - extra, window.right + extra};
}

// research/78 "The hybrid's outer band": an eye rendered the union of the eyes' horizontal views (tangents `left`..`right`,
// `width` pixels); only its own view (`ownLeft`..`ownRight`) goes to OpenXR. The columns [x0, x1) to submit and the tangents
// at their exact edges. False: nothing sensible to crop (a degenerate window), the view stays as it was. ME2's and ME3's submit.
struct OwnViewCrop { int x0{}, x1{}; float left{}, right{}; };
inline bool CropToOwnView(float left, float right, float ownLeft, float ownRight, int width, OwnViewCrop& out) noexcept {
    const float ol = ownLeft > left ? ownLeft : left;
    const float orr = ownRight < right ? ownRight : right;
    if (!(right - left > 1e-4f) || !(orr - ol > 1e-4f) || width <= 1) return false;
    int x0 = static_cast<int>(std::lround((ol - left) / (right - left) * width));
    x0 = x0 < 0 ? 0 : x0 > width - 1 ? width - 1 : x0;
    int x1 = static_cast<int>(std::lround((orr - left) / (right - left) * width));
    x1 = x1 < x0 + 1 ? x0 + 1 : x1 > width ? width : x1;
    out = {x0, x1, left + (right - left) * x0 / width, left + (right - left) * x1 / width};
    return true;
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

// The depth capture's pass whose depth belongs to each eye this frame, for the power VFX (MevrSeams::EyeEffects; research/78
// "The effects' depth under the hybrid"). Pass 0 is the frame's first render: under the hybrid the full eye, whichever eye
// that is (it alternates), and pass 1 the other eye's near render; a hybrid frame that could not warp shows pass 0 in both
// eyes. The renderers reset it with frameEvidence at each frame's start; the controller's Render sets it.
struct EyeDepthPasses {
    int pass[2] = {0, 1};
};
inline thread_local EyeDepthPasses eyeDepthPasses;
// A frame with the near render: the full eye (`fullEye`, pass 0) reads pass 0; the warped eye reads its own near render
// (pass 1: its hands and gun, nothing past the near range); a frame that could not warp shows pass 0 in both eyes.
inline EyeDepthPasses HybridEyeDepthPasses(int fullEye, bool warped) noexcept {
    EyeDepthPasses out;
    if (fullEye != 0 && fullEye != 1) return out;
    out.pass[fullEye] = 0;
    out.pass[1 - fullEye] = warped ? 1 : 0;
    return out;
}
} // namespace mevr::host::alternate_eye
