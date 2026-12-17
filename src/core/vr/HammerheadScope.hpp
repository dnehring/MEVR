// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

// The Hammerhead's gun-camera zoom on its forward display (the owner, 2026-12-16: "Mako V2 style zoom"; game/HammerheadScope):
// the rules, free of the engine. The right stick's click steps the field as the Mako V2's does (game/CockpitProbe's ZoomTick:
// 30, 12, 5 degrees, then off); the package's 20 scope rows sweep in from the top while a field is held and out from the
// bottom when it isn't; the reticle shows once the picture is whole.
namespace mevr::vr::hammerhead_scope {

inline constexpr std::array<float, 3> kFields{30.0f, 12.0f, 5.0f};  // horizontal, degrees (ME1's Mako V2)
inline constexpr int kRows = 20;                                    // tools/hammerhead/scope's Rows
// The picture's width over its height in the cook's tangent space (tools/hammerhead/scope: 3.6218 x 0.8200 from the eye):
// the render target keeps it, so the picture is magnified alike both ways.
inline constexpr float kAspect = 4.417f;
inline constexpr float kSweepInSeconds = 0.42f;   // the Mako V2 film's travel (CockpitProbe UpdateOptics)
inline constexpr float kSweepOutSeconds = 0.30f;

// The field after a press of the click: off to the widest, then each narrower one, then off.
inline float NextField(float current) {
    if (current <= 0.0f) return kFields.front();
    for (float const field : kFields) {
        if (field < current - 0.5f) return field;
    }
    return 0.0f;
}

struct Shown {
    int rows = 0;          // the top `rows` of the kRows rows are drawn
    bool reticle = false;  // the whole picture is up
    bool capture = false;  // the camera must render (any row drawn, or about to be)
};

// One step of the sweep: `progress` (0 nothing, 1 the whole picture) toward `on`.
inline Shown Advance(float& progress, bool on, float deltaSeconds) {
    float const dt = std::clamp(deltaSeconds, 0.0f, 0.1f);
    progress = on ? std::min(1.0f, progress + dt / kSweepInSeconds) : std::max(0.0f, progress - dt / kSweepOutSeconds);
    float const eased = progress * progress * (3.0f - 2.0f * progress);
    Shown shown;
    shown.rows = progress >= 1.0f ? kRows : std::clamp(static_cast<int>(std::ceil(eased * kRows)), 0, kRows);
    shown.reticle = progress >= 1.0f;
    shown.capture = on || progress > 0.0f;
    return shown;
}

// The render target's height for a width, keeping kAspect (even, at least 16).
inline int TargetHeight(int width) {
    int const h = static_cast<int>(std::lround(static_cast<float>(width) / kAspect));
    return std::max(16, h + (h & 1));
}

} // namespace mevr::vr::hammerhead_scope
