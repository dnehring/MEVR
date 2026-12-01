// SPDX-License-Identifier: MIT
#pragma once

// A screen rectangle worked out on the CPU's symmetric window, moved onto an eye's own off-centre frustum.
//
// In the life-size stereo's mode 2 an eye's image is drawn through its own frustum (the GPU matrix), while the engine's
// CPU-side matrices keep the symmetric window that holds both eyes. The engine's scissor rects (each light's and each
// projected shadow's screen bounds) are worked out on the CPU's window, so in the eye's image they land several degrees
// off, in opposite directions for the two eyes, and cut the light short: an unlit band with a straight edge, in one eye
// (the owner's ME2 reports of 2026-11-29 and -30, research/102 section 5d). Both projections share the eye point and the
// view axis, so the move is linear in the tangent: a window column u (0 left, 1 right) looks along (2u - 1) * cpuTanH,
// and that tangent is the eye's column (tan - tanL) / (tanR - tanL); rows alike, top down.

namespace mevr::vr::window_rect {

struct Frustum {
    float tanL, tanR, tanU, tanD;  // signed: left and down negative
};

// A window column (0 left .. 1 right) as the eye's column; a window row (0 top .. 1 bottom) as the eye's row.
constexpr float MapU(float u, float cpuTanH, Frustum const& eye) {
    return ((2.0f * u - 1.0f) * cpuTanH - eye.tanL) / (eye.tanR - eye.tanL);
}
constexpr float MapV(float v, float cpuTanV, Frustum const& eye) {
    return (eye.tanU - (1.0f - 2.0f * v) * cpuTanV) / (eye.tanU - eye.tanD);
}

constexpr bool Usable(float cpuTanH, float cpuTanV, Frustum const& eye) {
    return cpuTanH > 0.01f && cpuTanV > 0.01f && eye.tanR - eye.tanL > 0.01f && eye.tanU - eye.tanD > 0.01f;
}

struct Rect {
    long left, top, right, bottom;
};

constexpr long FloorToLong(float x) {
    long const i = static_cast<long>(x);
    return static_cast<float>(i) > x ? i - 1 : i;
}
constexpr long CeilToLong(float x) {
    long const i = static_cast<long>(x);
    return static_cast<float>(i) < x ? i + 1 : i;
}

// The rect `r` (pixels of a viewport at vpX, vpY of vpW x vpH) as the union of itself and its place in the eye's image,
// a pixel wider each side, inside the viewport. The union, so a rect the engine did work out for the eye is never made
// smaller: the result only ever shows more of a light.
constexpr Rect Widen(Rect const& r, float vpX, float vpY, float vpW, float vpH, float cpuTanH, float cpuTanV, Frustum const& eye) {
    if (!Usable(cpuTanH, cpuTanV, eye) || vpW < 1.0f || vpH < 1.0f) {
        return r;
    }
    float const u0 = MapU((static_cast<float>(r.left) - vpX) / vpW, cpuTanH, eye);
    float const u1 = MapU((static_cast<float>(r.right) - vpX) / vpW, cpuTanH, eye);
    float const v0 = MapV((static_cast<float>(r.top) - vpY) / vpH, cpuTanV, eye);
    float const v1 = MapV((static_cast<float>(r.bottom) - vpY) / vpH, cpuTanV, eye);
    long const minX = FloorToLong(vpX), minY = FloorToLong(vpY);
    long const maxX = CeilToLong(vpX + vpW), maxY = CeilToLong(vpY + vpH);
    auto const clamp = [](long v, long lo, long hi) { return v < lo ? lo : (v > hi ? hi : v); };
    long const left = clamp(FloorToLong(vpX + u0 * vpW) - 1, minX, maxX);
    long const right = clamp(CeilToLong(vpX + u1 * vpW) + 1, minX, maxX);
    long const top = clamp(FloorToLong(vpY + v0 * vpH) - 1, minY, maxY);
    long const bottom = clamp(CeilToLong(vpY + v1 * vpH) + 1, minY, maxY);
    return {left < r.left ? left : r.left, top < r.top ? top : r.top, right > r.right ? right : r.right,
            bottom > r.bottom ? bottom : r.bottom};
}

constexpr bool Near(float a, float b) {
    return (a > b ? a - b : b - a) < 0.001f;
}
// A symmetric eye on its own window: nothing moves.
static_assert(Near(MapU(0.25f, 1.0f, {-1.0f, 1.0f, 1.0f, -1.0f}), 0.25f) && Near(MapV(0.7f, 1.0f, {-1.0f, 1.0f, 1.0f, -1.0f}), 0.7f));
// A right eye (40 deg left, 54 right) on a +-54 deg window: the window's centre column is left of the eye's centre, the
// eye's own left edge (tan -0.839) is the eye's column 0, the window's right edge its column 1.
static_assert(MapU(0.5f, 1.376f, {-0.839f, 1.376f, 0.966f, -1.428f}) < 0.5f);
static_assert(Near(MapU(0.5f * (1.0f - 0.839f / 1.376f), 1.376f, {-0.839f, 1.376f, 0.966f, -1.428f}), 0.0f));
static_assert(Near(MapU(1.0f, 1.376f, {-0.839f, 1.376f, 0.966f, -1.428f}), 1.0f));
// Rows: the window's top (tan +1.428) is above the eye's top (0.966): a negative row; the bottoms meet.
static_assert(MapV(0.0f, 1.428f, {-0.839f, 1.376f, 0.966f, -1.428f}) < 0.0f);
static_assert(Near(MapV(1.0f, 1.428f, {-0.839f, 1.376f, 0.966f, -1.428f}), 1.0f));
// The union never shrinks a rect, and stays inside the viewport.
static_assert(Widen({1000, 500, 2000, 1500}, 0, 0, 4352, 2448, 1.376f, 1.428f, {-0.839f, 1.376f, 0.966f, -1.428f}).left < 1000);
static_assert(Widen({1000, 500, 2000, 1500}, 0, 0, 4352, 2448, 1.376f, 1.428f, {-0.839f, 1.376f, 0.966f, -1.428f}).right == 2000);
static_assert(Widen({0, 0, 4352, 2448}, 0, 0, 4352, 2448, 1.376f, 1.428f, {-0.839f, 1.376f, 0.966f, -1.428f}).left == 0);
static_assert(Widen({10, 10, 20, 20}, 0, 0, 100, 100, 0.0f, 1.0f, {-1.0f, 1.0f, 1.0f, -1.0f}).left == 10);

}  // namespace mevr::vr::window_rect
