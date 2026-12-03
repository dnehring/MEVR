// SPDX-License-Identifier: MIT
// The power wheel's look (plugin/PowerWheelDraw.hpp).

#include "plugin/PowerWheelDraw.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <fstream>
#include <iterator>
#include <numbers>

#include "core/gfx/Swf.hpp"
#include "core/gfx/SwfFont.hpp"

namespace mevr::host::power_wheel_draw {
namespace {

namespace pw = vr::power_wheel;

constexpr float kPi = std::numbers::pi_v<float>;
constexpr ImVec2 kCentre{kCentreX, kCentreY};

// ---- Colours (sRGB, as ImGui blends them) ------------------------------------------------------------------------------
constexpr ImU32 Rgba(int r, int g, int b, int a = 255) {
    return IM_COL32(r, g, b, a);
}
ImU32 WithAlpha(ImU32 colour, float alpha) {
    float const a = static_cast<float>((colour >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(alpha, 0.0f, 1.0f);
    return (colour & ~IM_COL32_A_MASK) | (static_cast<ImU32>(std::lround(a)) << IM_COL32_A_SHIFT);
}

struct Theme {
    ImU32 border;      // the tile's edge
    ImU32 borderCore;  // a thin brighter line on it
    ImU32 inset;       // the second outline inside
    ImU32 fillEdge;    // the fill at the border (the game's wheel buttons are brightest at their edges)...
    ImU32 fillCentre;  // ...falling off toward the middle
    ImU32 scanlines;   // the game's panels' fine horizontal lines
    ImU32 label;
};
// LE1's own colours, sampled from its HUD and main wheel textures (Startup_INT.pcc, GUI_SF_HUD.PC_ME_HUD and
// GUI_SF_InGameGui.PC_MainWheel, 2026-11-04): lines (125, 211, 232); a wheel button's blue fill (40, 133, 172) at its
// edge to (23, 72, 104) inside; the chosen button's orange (220, 103, 27) to (117, 48, 2); frames' orange (255, 157, 90);
// panels' deep indigo (3, 19, 96) with fine scanlines. The middles here are darker than the game's, for the icons.
// Since 2026-11-05 (the user: "like it could be projected from the omni tool", the chosen tile "change color to make it
// obvious"): every tile is the omni-tool's projection, thin orange light over see-through glass (the gauntlet's hologram,
// game/OmniTool: mid (233, 147, 81), core (255, 205, 103)); the chosen one turns to ME1's own UI cyan.
Theme Omni() {
    return {Rgba(240, 150, 75, 235), Rgba(255, 214, 160, 200), Rgba(240, 150, 75, 50), Rgba(160, 76, 26, 120), Rgba(100, 42, 12, 70),
        Rgba(0, 0, 0, 70), Rgba(255, 204, 150)};
}
Theme Chosen() {
    return {Rgba(140, 220, 255), Rgba(225, 248, 255), Rgba(140, 220, 255, 70), Rgba(60, 150, 205, 175), Rgba(22, 74, 122, 130),
        Rgba(0, 0, 0, 70), Rgba(240, 252, 255)};
}
ImU32 Mix(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto channel = [&](int shift) {
        float const x = static_cast<float>((a >> shift) & 0xFF);
        float const y = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<ImU32>(std::lround(x + (y - x) * t)) << shift;
    };
    return channel(IM_COL32_R_SHIFT) | channel(IM_COL32_G_SHIFT) | channel(IM_COL32_B_SHIFT) | channel(IM_COL32_A_SHIFT);
}
constexpr ImU32 kLight = Rgba(255, 160, 80);        // the projection's light
constexpr ImU32 kLightChosen = Rgba(120, 210, 255);  // ...toward the chosen tile
constexpr ImU32 kEmitter = Rgba(255, 210, 150);      // the omni-tool's emitter
// The hint card's and the lock marker's lines, in the same projection's colours.
constexpr ImU32 kLine = Rgba(240, 150, 75);
constexpr ImU32 kChevron = Rgba(255, 214, 160);
constexpr ImU32 kBeamCore = Rgba(255, 232, 196);

// ---- Geometry -----------------------------------------------------------------------------------------------------------
pw::Vec2 Dir(float deg) {
    return {std::cos(deg * kPi / 180.0f), std::sin(deg * kPi / 180.0f)};
}
pw::Vec2 Add(pw::Vec2 a, pw::Vec2 b) {
    return {a.x + b.x, a.y + b.y};
}
pw::Vec2 Mul(pw::Vec2 a, float k) {
    return {a.x * k, a.y * k};
}
ImVec2 ToCanvas(pw::Vec2 p) {
    return {kCentre.x + p.x, kCentre.y - p.y};
}
std::vector<ImVec2> ToCanvas(std::vector<pw::Vec2> const& points) {
    std::vector<ImVec2> out;
    out.reserve(points.size());
    for (pw::Vec2 p : points) {
        out.push_back(ToCanvas(p));
    }
    return out;
}
float Ease(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

// Where a horizontal line crosses a polygon: its leftmost and rightmost crossing (false: it doesn't).
bool SpanAt(std::vector<ImVec2> const& polygon, float y, float& left, float& right) {
    left = FLT_MAX;
    right = -FLT_MAX;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        ImVec2 const a = polygon[i];
        ImVec2 const b = polygon[j];
        if ((a.y > y) != (b.y > y)) {
            float const x = a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y);
            left = std::min(left, x);
            right = std::max(right, x);
        }
    }
    return left <= right;
}

// The strip as triangles, each vertex its own colour (the glass: darker toward the palm).
void FillStrip(ImDrawList* dl, pw::Strip const& strip, ImU32 inner, ImU32 outer) {
    std::size_t const n = strip.outer.size();
    if (n < 2) {
        return;
    }
    ImVec2 const uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(static_cast<int>((n - 1) * 6), static_cast<int>(n * 2));
    ImDrawIdx const base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
    for (std::size_t i = 0; i < n; ++i) {
        dl->PrimWriteVtx(ToCanvas(strip.outer[i]), uv, outer);
        dl->PrimWriteVtx(ToCanvas(strip.inner[i]), uv, inner);
    }
    for (std::size_t i = 0; i + 1 < n; ++i) {
        auto const o0 = static_cast<ImDrawIdx>(base + i * 2);
        auto const i0 = static_cast<ImDrawIdx>(o0 + 1);
        auto const o1 = static_cast<ImDrawIdx>(o0 + 2);
        auto const i1 = static_cast<ImDrawIdx>(o0 + 3);
        dl->PrimWriteIdx(o0);
        dl->PrimWriteIdx(o1);
        dl->PrimWriteIdx(i1);
        dl->PrimWriteIdx(o0);
        dl->PrimWriteIdx(i1);
        dl->PrimWriteIdx(i0);
    }
}

// A dashed circle: `on` degrees drawn, `off` skipped.
void DashedCircle(ImDrawList* dl, ImVec2 c, float r, ImU32 colour, float thickness, float on, float off, float phase = 0.0f) {
    for (float a = phase; a < phase + 360.0f; a += on + off) {
        dl->PathArcTo(c, r, a * kPi / 180.0f, (a + on) * kPi / 180.0f, 6);
        dl->PathStroke(colour, 0, thickness);
    }
}

// ---- Text --------------------------------------------------------------------------------------------------------------
std::string Upper(std::string text) {
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return text;
}
float GlyphWidth(ImFont* font, float size, char c) {
    char const glyph[2] = {c, 0};
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, glyph).x;
}
float TrackedWidth(ImFont* font, float size, std::string const& text, float tracking) {
    float width = 0.0f;
    for (char c : text) {
        width += GlyphWidth(font, size, c) + tracking;
    }
    return text.empty() ? 0.0f : width - tracking;
}
// Letter-spaced, centred on `centreX`, its top at `top`.
void TrackedCentred(ImDrawList* dl, ImFont* font, float size, float centreX, float top, ImU32 colour, std::string const& text, float tracking) {
    float x = centreX - TrackedWidth(font, size, text, tracking) * 0.5f;
    char glyph[2] = {0, 0};
    for (char c : text) {
        glyph[0] = c;
        dl->AddText(font, size, {std::floor(x), std::floor(top)}, colour, glyph);
        x += GlyphWidth(font, size, c) + tracking;
    }
}

// ---- Pieces ------------------------------------------------------------------------------------------------------------
// A chevron pointing along `dir` (wheel coordinates), its tip at `tip`.
void Chevron(ImDrawList* dl, pw::Vec2 tip, pw::Vec2 dir, float halfWidth, float height, float thickness, ImU32 colour) {
    pw::Vec2 const side{-dir.y, dir.x};
    auto at = [&](float u, float v) { return ToCanvas(Add(tip, Add(Mul(dir, u - height), Mul(side, v)))); };
    std::array<ImVec2, 6> const points{at(height, 0.0f), at(0.0f, halfWidth), at(-thickness, halfWidth), at(height - thickness * 1.15f, 0.0f),
        at(-thickness, -halfWidth), at(0.0f, -halfWidth)};
    dl->AddConcavePolyFilled(points.data(), static_cast<int>(points.size()), colour);
}

// A small diamond (the node where a spoke meets a tile).
void Node(ImDrawList* dl, ImVec2 c, float r, ImU32 colour) {
    std::array<ImVec2, 4> const points{ImVec2{c.x, c.y - r}, ImVec2{c.x + r, c.y}, ImVec2{c.x, c.y + r}, ImVec2{c.x - r, c.y}};
    dl->AddConvexPolyFilled(points.data(), 4, colour);
}

// Our N7 mark for the palm: a slanted N and 7 in white, a red stripe with a white edge along the 7's stem.
void N7(ImDrawList* dl, ImVec2 c, float s, float alpha) {
    constexpr float kSlant = 0.12f;
    constexpr float kShift = -5.0f;  // centres the mark (it runs from x -34 to 45)
    auto at = [&](float x, float y) { return ImVec2{c.x + (x + kShift + kSlant * y) * s, c.y - y * s}; };
    std::array<ImVec2, 10> const n{at(-36.0f, 18.0f), at(-29.0f, 18.0f), at(-9.5f, -8.5f), at(-9.5f, 18.0f), at(-3.0f, 18.0f),
        at(-3.0f, -18.0f), at(-10.0f, -18.0f), at(-29.5f, 8.5f), at(-29.5f, -18.0f), at(-36.0f, -18.0f)};
    std::array<ImVec2, 7> const seven{at(3.0f, 18.0f), at(30.0f, 18.0f), at(30.0f, 11.5f), at(13.5f, -18.0f), at(6.0f, -18.0f), at(21.5f, 11.5f),
        at(3.0f, 11.5f)};
    std::array<ImVec2, 4> const red{at(35.0f, 12.0f), at(41.0f, 12.0f), at(25.0f, -18.0f), at(19.0f, -18.0f)};
    std::array<ImVec2, 4> const edge{at(42.5f, 12.0f), at(44.5f, 12.0f), at(28.5f, -18.0f), at(26.5f, -18.0f)};
    ImU32 const white = WithAlpha(Rgba(206, 212, 226), alpha);
    dl->AddConcavePolyFilled(n.data(), static_cast<int>(n.size()), white);
    dl->AddConcavePolyFilled(seven.data(), static_cast<int>(seven.size()), white);
    dl->AddConvexPolyFilled(red.data(), 4, WithAlpha(Rgba(226, 42, 40), alpha));
    dl->AddConvexPolyFilled(edge.data(), 4, white);
}

struct TileDraw {
    int index = 0;
    float angle = 0.0f;
    pw::Strip strip;
    float scale = 1.0f;    // the chosen tile grows...
    float push = 0.0f;     // ...and comes out
    float middle = 0.0f;   // the radius it grows about
    float centre = 0.0f;   // its middle's radius as drawn (grown, pushed out, opened)
    bool chosen = false;
    float halfWidthDeg = 22.0f;
    float depth = 188.0f;  // outer radius less inner (the squad wheel's rows are shallower)
};

void DrawTile(ImDrawList* dl, Fonts const& fonts, WheelView const& view, Entry const& entry, TileDraw const& t, float alpha) {
    Theme const theme = t.chosen ? Chosen() : Omni();
    float const dim = entry.enabled ? 1.0f : 0.5f;
    std::vector<ImVec2> const outline = ToCanvas(pw::Outline(t.strip));

    // The game's button fill: brightest at the border, falling off toward the middle (the outline shrunk about the tile's
    // middle in rings, each vertex its own colour; the middle a fan).
    {
        constexpr int kRings = 8;
        constexpr float kInnermost = 0.5f;
        ImVec2 const uv = ImGui::GetFontTexUvWhitePixel();
        ImVec2 const pivot = ToCanvas(Mul(Dir(t.angle), t.centre));
        std::vector<std::vector<ImVec2>> rings;
        std::vector<ImU32> colours;
        for (int k = 0; k <= kRings; ++k) {
            float const u = static_cast<float>(k) / static_cast<float>(kRings);
            rings.push_back(ToCanvas(pw::Outline(pw::Transformed(t.strip, t.angle, t.centre, 1.0f - (1.0f - kInnermost) * u, 0.0f))));
            float const falloff = 1.0f - std::pow(1.0f - u, 2.4f);
            colours.push_back(WithAlpha(Mix(theme.fillEdge, theme.fillCentre, falloff), alpha * (entry.enabled ? 1.0f : 0.8f)));
        }
        std::size_t const n = rings.front().size();
        for (int k = 0; k < kRings; ++k) {
            dl->PrimReserve(static_cast<int>(n * 6), static_cast<int>(n * 2));
            ImDrawIdx const base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
            for (std::size_t i = 0; i < n; ++i) {
                dl->PrimWriteVtx(rings[static_cast<std::size_t>(k)][i], uv, colours[static_cast<std::size_t>(k)]);
                dl->PrimWriteVtx(rings[static_cast<std::size_t>(k) + 1][i], uv, colours[static_cast<std::size_t>(k) + 1]);
            }
            for (std::size_t i = 0; i < n; ++i) {
                std::size_t const j = (i + 1) % n;
                auto const a0 = static_cast<ImDrawIdx>(base + i * 2);
                auto const a1 = static_cast<ImDrawIdx>(a0 + 1);
                auto const b0 = static_cast<ImDrawIdx>(base + j * 2);
                auto const b1 = static_cast<ImDrawIdx>(b0 + 1);
                dl->PrimWriteIdx(a0);
                dl->PrimWriteIdx(b0);
                dl->PrimWriteIdx(b1);
                dl->PrimWriteIdx(a0);
                dl->PrimWriteIdx(b1);
                dl->PrimWriteIdx(a1);
            }
        }
        std::vector<ImVec2> const& last = rings.back();
        dl->PrimReserve(static_cast<int>(last.size() * 3), static_cast<int>(last.size() + 1));
        ImDrawIdx const base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
        dl->PrimWriteVtx(pivot, uv, colours.back());
        for (ImVec2 p : last) {
            dl->PrimWriteVtx(p, uv, colours.back());
        }
        for (std::size_t i = 0; i < last.size(); ++i) {
            dl->PrimWriteIdx(base);
            dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + i));
            dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + (i + 1) % last.size()));
        }
    }
    // The game's panels' fine horizontal scanlines, inside an inset of the border.
    pw::Strip const insetStrip = pw::Transformed(t.strip, t.angle, t.centre, 0.94f, 0.0f);
    std::vector<ImVec2> const inset = ToCanvas(pw::Outline(insetStrip));
    {
        float y0 = FLT_MAX;
        float y1 = -FLT_MAX;
        for (ImVec2 p : inset) {
            y0 = std::min(y0, p.y);
            y1 = std::max(y1, p.y);
        }
        ImU32 const line = WithAlpha(theme.scanlines, alpha * dim);
        for (float y = std::floor(y0) + 1.5f; y < y1; y += 3.0f) {
            float left = 0.0f;
            float right = 0.0f;
            if (SpanAt(inset, y, left, right) && right - left > 4.0f) {
                dl->AddLine({left + 1.0f, y}, {right - 1.0f, y}, line, 1.0f);
            }
        }
    }
    dl->AddPolyline(inset.data(), static_cast<int>(inset.size()), WithAlpha(theme.inset, alpha * dim), ImDrawFlags_Closed, 1.2f);

    // Its cooldown, as the game's HUD shows it (the owner, 2026-12-01: "like water filling up a container"): the tile fills
    // from its bottom as it recharges, level whatever the tile's angle (the canvas is upright); the part still to fill is veiled,
    // the surface a bright line; the border dim until it is ready. The clip rects cut exactly to the tile's own shape, so a
    // tile the level splits in two (an arch's feet) fills as two pools.
    float const thickness = t.chosen ? 2.6f : 1.8f;
    ImU32 const border = WithAlpha(theme.border, alpha * dim);
    if (entry.cooldown > 0.0f) {
        float top = FLT_MAX;
        float bottom = -FLT_MAX;
        for (ImVec2 p : outline) {
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
        float const charged = 1.0f - std::clamp(entry.cooldown, 0.0f, 1.0f);
        float const level = bottom - charged * (bottom - top);
        dl->PushClipRect({0.0f, top - 4.0f}, {static_cast<float>(kCanvas), level}, true);
        FillStrip(dl, t.strip, WithAlpha(Rgba(0, 0, 0, 175), alpha), WithAlpha(Rgba(0, 0, 0, 135), alpha));
        dl->PopClipRect();
        if (charged > 0.0f) {
            dl->PushClipRect({0.0f, level - 1.0f}, {static_cast<float>(kCanvas), level + 1.0f}, true);
            FillStrip(dl, t.strip, WithAlpha(theme.border, alpha * 0.9f), WithAlpha(theme.border, alpha * 0.9f));
            dl->PopClipRect();
        }
        dl->AddPolyline(outline.data(), static_cast<int>(outline.size()), WithAlpha(theme.border, alpha * 0.35f), ImDrawFlags_Closed, thickness);
    } else {
        dl->AddPolyline(outline.data(), static_cast<int>(outline.size()), border, ImDrawFlags_Closed, thickness);
        dl->AddPolyline(outline.data(), static_cast<int>(outline.size()), WithAlpha(theme.borderCore, alpha * dim * (t.chosen ? 0.9f : 0.55f)),
            ImDrawFlags_Closed, t.chosen ? 1.6f : 1.0f);
    }

    // The icon over the name, upright whatever the tile's angle.
    pw::Vec2 const middle = Mul(Dir(t.angle), t.centre + (view.tile.outerRadius - view.tile.innerRadius) * 0.02f);
    ImVec2 const c = ToCanvas(middle);
    bool const squad = !view.angles.empty();
    float iconSize = 0.70f * (view.tile.outerRadius - view.tile.innerRadius) * t.scale;
    float labelSize = (fonts.gameFont ? 34.0f : 42.0f) * (t.chosen ? 1.06f : 1.0f);
    if (squad) {
        // The squad's wheel: the icon and the name fit the tile's own depth (a row of two is shallower) and its width at its
        // middle, less a margin (a crowded side's tile is narrower).
        float const depthShare = std::clamp(t.depth / (view.tile.outerRadius - view.tile.innerRadius), 0.0f, 1.0f);
        float const iconShare = depthShare >= 0.99f ? 0.70f : 0.62f;  // a row of two leaves the name more of its depth
        iconSize = std::min(iconShare * t.depth * t.scale, 1.6f * t.centre * std::tan(t.halfWidthDeg * kPi / 180.0f));
        labelSize *= std::max(0.72f, depthShare);
        // With the weapons' band the rings are drawn smaller on a wider quad: the depth share is the ring's own (depth over the
        // scaled tile), the text as much smaller.
        float const k = std::clamp(view.scale, 0.3f, 1.0f);
        if (k < 1.0f) {
            float const share = std::clamp(t.depth / ((view.tile.outerRadius - view.tile.innerRadius) * k), 0.0f, 1.0f);
            iconSize = std::min((share >= 0.99f ? 0.70f : 0.62f) * t.depth * t.scale, 1.6f * t.centre * std::tan(t.halfWidthDeg * kPi / 180.0f));
            labelSize = (fonts.gameFont ? 34.0f : 42.0f) * (t.chosen ? 1.06f : 1.0f) * std::max(0.72f, share) * k;
        }
    }
    float const iconTop = c.y - iconSize * 0.66f;
    float const labelTop = iconTop + iconSize * 0.94f;
    if (entry.icon != 0) {
        // The icons are white light (power_icons::Hologram): tinted the tile's colour.
        ImU32 const tint = entry.enabled ? WithAlpha(t.chosen ? Rgba(235, 250, 255) : Rgba(255, 185, 110), alpha)
                                         : WithAlpha(Rgba(150, 120, 100), alpha * 0.6f);
        dl->AddImage(ImTextureRef(entry.icon), {c.x - iconSize * 0.5f, iconTop}, {c.x + iconSize * 0.5f, iconTop + iconSize}, {0.0f, 0.0f},
            {1.0f, 1.0f}, tint);
    }
    bool const upper = view.upperCase || fonts.gameFont;  // the game's Biomass, as the game sets it: capitals
    std::string const text = upper ? Upper(entry.label) : entry.label;
    float left = 0.0f;
    float right = 0.0f;
    float centreX = c.x;
    float room = 240.0f;
    if (SpanAt(outline, labelTop + labelSize * 0.5f, left, right)) {
        centreX = (left + right) * 0.5f;
        room = right - left - 26.0f;
    }
    float size = labelSize;
    float const tracking = fonts.gameFont ? 1.2f : upper ? 2.4f : 0.8f;
    float const width = TrackedWidth(fonts.label, size, text, tracking);
    ImU32 const colour = WithAlpha(theme.label, alpha * dim);
    // A long name on a narrow tile goes on two lines (split at the space nearest its middle) rather than shrinking far.
    std::size_t const space = [&] {
        std::size_t best = std::string::npos;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == ' ' && (best == std::string::npos ||
                                      std::abs(static_cast<int>(i) * 2 - static_cast<int>(text.size())) <
                                          std::abs(static_cast<int>(best) * 2 - static_cast<int>(text.size())))) {
                best = i;
            }
        }
        return best;
    }();
    if (width > room * 1.25f && space != std::string::npos) {
        std::string const first = text.substr(0, space);
        std::string const second = text.substr(space + 1);
        size = labelSize * 0.82f;
        float const longest = std::max(TrackedWidth(fonts.label, size, first, tracking), TrackedWidth(fonts.label, size, second, tracking));
        if (longest > room && longest > 0.0f) {
            size = std::max(size * room / longest, labelSize * 0.55f);
        }
        float const top = labelTop + labelSize * 0.5f - size * 0.95f;
        TrackedCentred(dl, fonts.label, size, centreX, top, colour, first, tracking);
        TrackedCentred(dl, fonts.label, size, centreX, top + size * 0.92f, colour, second, tracking);
        return;
    }
    if (width > room && width > 0.0f) {
        size = std::max(size * room / width, size * 0.6f);
    }
    TrackedCentred(dl, fonts.label, size, centreX, labelTop + (labelSize - size) * 0.5f, colour, text, tracking);
}

// A squadmate's weapon on the squad's wheel (2026-12-03, the owner: "visually a little different"): not the powers' lit glass but
// dark smoked glass with thin steel lines, bright ticks at its four corners, the gun's silhouette in steel white over its name;
// the one the squadmate holds edged in the omni-tool's orange with a bar along its outer edge; lit, ME1's cyan as the powers.
void DrawWeaponTile(ImDrawList* dl, Fonts const& fonts, Entry const& entry, TileDraw const& t, float alpha) {
    constexpr ImU32 kSteel = Rgba(186, 212, 232, 215);
    constexpr ImU32 kSteelCore = Rgba(236, 246, 255, 200);
    constexpr ImU32 kHeld = Rgba(255, 166, 92, 235);
    ImU32 const line = t.chosen ? Chosen().border : entry.inHand ? kHeld : kSteel;
    std::vector<ImVec2> const outline = ToCanvas(pw::Outline(t.strip));
    FillStrip(dl, t.strip, WithAlpha(t.chosen ? Rgba(22, 66, 104, 170) : Rgba(10, 18, 28, 150), alpha),
        WithAlpha(t.chosen ? Rgba(12, 40, 70, 150) : Rgba(6, 10, 16, 120), alpha));
    dl->AddPolyline(outline.data(), static_cast<int>(outline.size()), WithAlpha(line, alpha * (t.chosen ? 1.0f : 0.75f)), ImDrawFlags_Closed,
        t.chosen ? 2.2f : 1.2f);
    // Corner ticks: short bright strokes along the edges from each corner of the strip.
    auto tick = [&](pw::Vec2 corner, pw::Vec2 toward) {
        pw::Vec2 const d{toward.x - corner.x, toward.y - corner.y};
        float const length = std::hypot(d.x, d.y);
        if (length < 1e-3f) {
            return;
        }
        float const k = std::min(14.0f, length * 0.3f) / length;
        dl->AddLine(ToCanvas(corner), ToCanvas({corner.x + d.x * k, corner.y + d.y * k}), WithAlpha(t.chosen ? Chosen().borderCore : kSteelCore, alpha),
            2.4f);
    };
    std::vector<pw::Vec2> const& inner = t.strip.inner;
    std::vector<pw::Vec2> const& outer = t.strip.outer;
    if (inner.size() >= 2 && outer.size() >= 2) {
        tick(inner.front(), inner[1]);
        tick(inner.front(), outer.front());
        tick(inner.back(), inner[inner.size() - 2]);
        tick(inner.back(), outer.back());
        tick(outer.front(), outer[1]);
        tick(outer.front(), inner.front());
        tick(outer.back(), outer[outer.size() - 2]);
        tick(outer.back(), inner.back());
    }
    if (entry.inHand && outer.size() >= 2) {
        // The weapon in hand: a bar along its outer edge, inset from the corners.
        std::vector<ImVec2> bar;
        std::size_t const from = outer.size() / 5;
        for (std::size_t i = from; i + from < outer.size(); ++i) {
            pw::Vec2 const p = outer[i];
            float const r = std::hypot(p.x, p.y);
            float const k = r > 1.0f ? (r - 4.0f) / r : 1.0f;
            bar.push_back(ToCanvas({p.x * k, p.y * k}));
        }
        if (bar.size() >= 2) {
            dl->AddPolyline(bar.data(), static_cast<int>(bar.size()), WithAlpha(kHeld, alpha), 0, 3.5f);
        }
    }
    // The gun over its name, upright: the icon as wide as the tile is across at its middle (on a side the band's depth, at the
    // top its length), the gun's silhouette filling about the middle half of the icon's square.
    ImVec2 const c = ToCanvas(Mul(Dir(t.angle), t.centre));
    float spanLeft = c.x - t.depth * 0.5f;
    float spanRight = c.x + t.depth * 0.5f;
    if (float l = 0.0f, r = 0.0f; SpanAt(outline, c.y - 4.0f, l, r)) {
        spanLeft = l;
        spanRight = r;
    }
    float const iconSize = std::clamp(std::min(spanRight - spanLeft - 8.0f, 1.25f * t.depth * t.scale), 24.0f, 120.0f);
    float const iconCentreX = (spanLeft + spanRight) * 0.5f;
    float const iconTop = c.y - 4.0f - iconSize * 0.5f - iconSize * 0.08f;
    if (entry.icon != 0) {
        ImU32 const tint = WithAlpha(t.chosen ? Rgba(235, 250, 255) : entry.inHand ? Rgba(255, 200, 150) : Rgba(214, 230, 245), alpha);
        dl->AddImage(ImTextureRef(entry.icon), {iconCentreX - iconSize * 0.5f, iconTop}, {iconCentreX + iconSize * 0.5f, iconTop + iconSize},
            {0.0f, 0.0f}, {1.0f, 1.0f}, tint);
    }
    std::string const text = Upper(entry.label);
    float size = (fonts.gameFont ? 19.0f : 22.0f) * (t.chosen ? 1.06f : 1.0f);
    float const tracking = fonts.gameFont ? 1.0f : 1.6f;
    float left = 0.0f;
    float right = 0.0f;
    float centreX = c.x;
    float room = 150.0f;
    float const labelTop = iconTop + iconSize * 0.80f;
    if (SpanAt(outline, labelTop + size * 0.5f, left, right)) {
        centreX = (left + right) * 0.5f;
        room = right - left - 10.0f;
    }
    float const width = TrackedWidth(fonts.label, size, text, tracking);
    if (width > room && width > 0.0f) {
        size = std::max(size * room / width, size * 0.6f);
    }
    TrackedCentred(dl, fonts.label, size, centreX, labelTop, WithAlpha(t.chosen ? Chosen().label : entry.inHand ? kHeld : kSteelCore, alpha),
        text, tracking);
}

// An open left hand's outline, palm toward the viewer, fingers up: four rounded fingers, the palm, the thumb out to the left.
// `palm` is the palm's centre, `s` the size (1: the hint card's hand, about 90 px tall).
void HandOutline(ImDrawList* dl, ImVec2 palm, float s, ImU32 line, float thickness) {
    auto finger = [&](float x, float top, float bottom) {
        dl->AddRect({palm.x + (x - 8.0f) * s, palm.y + top * s}, {palm.x + (x + 8.0f) * s, palm.y + bottom * s}, line, 8.0f * s, 0, thickness);
    };
    finger(-24.0f, -60.0f, -14.0f);
    finger(-8.0f, -70.0f, -14.0f);
    finger(8.0f, -66.0f, -14.0f);
    finger(24.0f, -54.0f, -14.0f);
    dl->AddRect({palm.x - 33.0f * s, palm.y - 18.0f * s}, {palm.x + 33.0f * s, palm.y + 34.0f * s}, line, 16.0f * s, 0, thickness);
    ImVec2 const base{palm.x - 30.0f * s, palm.y + 12.0f * s};
    ImVec2 const tip{palm.x - 50.0f * s, palm.y - 16.0f * s};
    float const r = 8.0f * s;
    float const along = std::atan2(tip.y - base.y, tip.x - base.x);
    dl->PathArcTo(tip, r, along - kPi * 0.5f, along + kPi * 0.5f, 12);
    dl->PathArcTo(base, r, along + kPi * 0.5f, along + kPi * 1.5f, 12);
    dl->PathStroke(line, ImDrawFlags_Closed, thickness);
}

ImVec2 Lerp(ImVec2 a, ImVec2 b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

// An arrow from `a` to `b` (a line and a head).
void Arrow(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 colour, float thickness) {
    dl->AddLine(a, b, colour, thickness);
    float const along = std::atan2(b.y - a.y, b.x - a.x);
    float const head = 12.0f;
    dl->AddLine(b, {b.x - head * std::cos(along - 0.5f), b.y - head * std::sin(along - 0.5f)}, colour, thickness);
    dl->AddLine(b, {b.x - head * std::cos(along + 0.5f), b.y - head * std::sin(along + 0.5f)}, colour, thickness);
}

// A person from the chest up, facing the viewer: the head and the shoulders' line down to the chest, in the box at `c`.
void Bust(ImDrawList* dl, ImVec2 c, ImU32 colour, float thickness) {
    dl->AddCircle({c.x, c.y - 52.0f}, 17.0f, colour, 24, thickness);
    std::array<ImVec2, 6> const body{ImVec2{c.x - 60.0f, c.y + 70.0f}, ImVec2{c.x - 54.0f, c.y - 8.0f}, ImVec2{c.x - 22.0f, c.y - 26.0f},
        ImVec2{c.x + 22.0f, c.y - 26.0f}, ImVec2{c.x + 54.0f, c.y - 8.0f}, ImVec2{c.x + 60.0f, c.y + 70.0f}};
    dl->AddPolyline(body.data(), static_cast<int>(body.size()), colour, 0, thickness);
}

// The gesture, looping every kLoopS in the card's left box (centre `c`): the hand goes there, does it, and the light answers.
void DrawGesture(ImDrawList* dl, pw::Coach coach, ImVec2 c, float time, float alpha) {
    constexpr float kLoopS = 1.8f;
    float const t = std::fmod(std::max(time, 0.0f), kLoopS) / kLoopS;  // 0..1 through the loop
    ImU32 const line = WithAlpha(Rgba(226, 244, 250), alpha);
    ImU32 const omni = WithAlpha(kLine, alpha);
    ImU32 const cyan = WithAlpha(kLightChosen, alpha);
    float const thick = 2.4f;
    auto ease = [](float x) { return Ease(std::clamp(x, 0.0f, 1.0f)); };
    switch (coach) {
    case pw::Coach::Target:
    case pw::Coach::Place:
    case pw::Coach::Forward: {
        // The hand rises toward the mark (brackets on an enemy, a ring on the ground, or straight ahead), then pushes into it.
        ImVec2 const mark{c.x + 48.0f, c.y - 50.0f};
        if (coach == pw::Coach::Target) {
            for (int sx = -1; sx <= 1; sx += 2) {
                for (int sy = -1; sy <= 1; sy += 2) {
                    ImVec2 const k{mark.x + 18.0f * static_cast<float>(sx), mark.y + 18.0f * static_cast<float>(sy)};
                    dl->AddLine(k, {k.x - 8.0f * static_cast<float>(sx), k.y}, t > 0.35f ? cyan : omni, 2.4f);
                    dl->AddLine(k, {k.x, k.y - 8.0f * static_cast<float>(sy)}, t > 0.35f ? cyan : omni, 2.4f);
                }
            }
        } else if (coach == pw::Coach::Place) {
            dl->AddEllipse(mark, ImVec2{24.0f, 9.0f}, t > 0.35f ? cyan : omni, 0.0f, 32, 2.2f);
        }
        float const raise = ease(t / 0.35f);                     // up toward it
        float const push = t > 0.45f ? ease((t - 0.45f) / 0.20f) : 0.0f;  // then a push into it
        ImVec2 const start{c.x - 45.0f, c.y + 48.0f};
        ImVec2 const aimed{c.x - 8.0f, c.y + 4.0f};
        ImVec2 const palm = Lerp(Lerp(start, aimed, raise), mark, push * 0.45f);
        float const size = 0.62f - 0.18f * push;  // smaller as it goes away from you
        HandOutline(dl, palm, size, line, thick);
        if (push > 0.0f && t < 0.85f) {
            Arrow(dl, {palm.x - 14.0f, palm.y + 30.0f}, {palm.x + 6.0f, palm.y + 8.0f}, cyan, 2.4f);
        }
        if (t > 0.62f && t < 0.9f) {  // the cast: a ring from the mark
            float const k = (t - 0.62f) / 0.28f;
            dl->AddCircle(mark, 10.0f + 26.0f * k, WithAlpha(kLightChosen, alpha * (1.0f - k)), 32, 2.0f);
        }
        break;
    }
    case pw::Coach::Chest:
    case pw::Coach::ChestPress:
    case pw::Coach::Raise: {
        // The hand comes in to the chest (or up over the head), stays, and a ring fills while it's held; for the chest press no
        // hold: a trigger by the hand clicks (filled) and the ring is whole at once.
        bool const press = coach == pw::Coach::ChestPress;
        ImVec2 const bustCentre{c.x + 10.0f, c.y + (coach == pw::Coach::Raise ? 36.0f : 20.0f)};
        Bust(dl, bustCentre, omni, 2.0f);
        ImVec2 const start{c.x - 52.0f, c.y + 64.0f};
        ImVec2 const at = coach != pw::Coach::Raise ? ImVec2{bustCentre.x + 6.0f, bustCentre.y + 18.0f} : ImVec2{bustCentre.x + 6.0f, bustCentre.y - 88.0f};
        float const come = ease(t / 0.35f);
        ImVec2 const palm = Lerp(start, at, come);
        HandOutline(dl, palm, 0.42f, line, thick);
        float const pressAt = 0.50f;
        if (press && t > 0.35f) {
            ImVec2 const trigger{palm.x - 24.0f, palm.y + 22.0f};
            bool const clicked = t >= pressAt && t < pressAt + 0.14f;
            if (clicked) {
                dl->AddCircleFilled(trigger, 6.0f, cyan, 20);
            } else {
                dl->AddCircle(trigger, 6.0f, omni, 20, 2.0f);
            }
        }
        if (t > 0.35f) {
            float const hold = press ? (t >= pressAt ? 1.0f : 0.0f) : std::clamp((t - 0.40f) / 0.30f, 0.0f, 1.0f);
            float const r = 30.0f;
            dl->PathArcTo(palm, r, -kPi * 0.5f, -kPi * 0.5f + 2.0f * kPi * hold, 40);
            dl->PathStroke(hold >= 1.0f ? cyan : omni, 0, 3.0f);
            if (hold >= 1.0f) {
                float const k = std::clamp((t - (press ? pressAt : 0.70f)) / 0.25f, 0.0f, 1.0f);
                dl->AddCircle(palm, r + 22.0f * k, WithAlpha(kLightChosen, alpha * (1.0f - k)), 40, 2.0f);
            }
        } else {
            Arrow(dl, Lerp(start, at, 0.15f), Lerp(start, at, 0.55f), omni, 2.0f);
        }
        break;
    }
    case pw::Coach::Gun: {
        // A pistol, side on; the hand comes down onto its top fast, and it lights up.
        ImVec2 const g{c.x + 4.0f, c.y + 42.0f};
        std::array<ImVec2, 8> const gun{ImVec2{g.x - 58.0f, g.y - 16.0f}, ImVec2{g.x + 56.0f, g.y - 16.0f}, ImVec2{g.x + 56.0f, g.y + 2.0f},
            ImVec2{g.x - 20.0f, g.y + 2.0f}, ImVec2{g.x - 30.0f, g.y + 46.0f}, ImVec2{g.x - 52.0f, g.y + 46.0f},
            ImVec2{g.x - 46.0f, g.y + 2.0f}, ImVec2{g.x - 58.0f, g.y + 2.0f}};
        float const hit = t > 0.30f && t < 0.62f ? 1.0f - (t - 0.30f) / 0.32f : 0.0f;
        dl->AddPolyline(gun.data(), static_cast<int>(gun.size()), hit > 0.0f ? cyan : omni, ImDrawFlags_Closed, 2.2f);
        ImVec2 const above{g.x - 6.0f, g.y - 90.0f};
        ImVec2 const onTop{g.x - 6.0f, g.y - 32.0f};
        float const down = t < 0.30f ? ease(t / 0.30f) * ease(t / 0.30f) : (t < 0.70f ? 1.0f : 1.0f - ease((t - 0.70f) / 0.30f));
        HandOutline(dl, Lerp(above, onTop, down), 0.42f, line, thick);
        if (t < 0.30f) {
            Arrow(dl, {above.x + 40.0f, above.y - 8.0f}, {above.x + 40.0f, above.y + 34.0f}, omni, 2.0f);
        }
        if (hit > 0.0f) {
            dl->AddLine({g.x - 66.0f, g.y - 24.0f}, {g.x + 64.0f, g.y - 24.0f}, WithAlpha(kLightChosen, alpha * hit), 3.0f);
        }
        break;
    }
    case pw::Coach::Biotics:  // drawn by DrawBioticGesture, one gesture at a time
    case pw::Coach::None:
        break;
    }
}

// ---- The Biotics card (research/88): the gestures in turn, the list of them with this save's powers -----------------------
// The order is vr::biotics' (lift, push, pull, shield, slam, then the fist layer's lift, push, pull, slam); the words are the
// card's own (the host doesn't link the core).
constexpr std::array<char const*, pw::kCoachGestures> kBioticNames{"LIFT", "PUSH", "PULL", "SHIELD", "SLAM", "LIFT", "PUNCH", "YANK",
    "SLAM"};
constexpr std::array<char const*, pw::kCoachGestures> kBioticHow{"palm up, low: raise it fast", "push your hand toward them",
    "arm out: yank it back to you", "hand on your chest: squeeze the grip", "palm down, high: bring it down fast",
    "a fist, low: raise it fast", "a fist: punch toward them", "a fist, arm out: yank it back to you",
    "a fist, high: bring it down fast"};
constexpr float kBioticLoopS = 2.2f;

bool BioticFist(int gesture) {
    return gesture >= 5;
}
// The open hand's motion a fist gesture repeats (lift 0, push 1, pull 2, slam 4).
int BioticMotion(int gesture) {
    switch (gesture) {
    case 5: return 0;
    case 6: return 1;
    case 7: return 2;
    case 8: return 4;
    default: break;
    }
    return gesture;
}

// A target hit by the gesture: a diamond (an enemy's chest marker) that the gesture moves.
void Diamond(ImDrawList* dl, ImVec2 c, float r, ImU32 colour, float thickness) {
    std::array<ImVec2, 4> const d{ImVec2{c.x, c.y - r}, ImVec2{c.x + r, c.y}, ImVec2{c.x, c.y + r}, ImVec2{c.x - r, c.y}};
    dl->AddPolyline(d.data(), 4, colour, ImDrawFlags_Closed, thickness);
}

// A closed hand at `c`, `s` as HandOutline's: the fist's block and its knuckles' lines.
void FistOutline(ImDrawList* dl, ImVec2 c, float s, ImU32 line, float thickness) {
    float const w = 34.0f * s / 0.40f * 0.5f;
    dl->AddRect({c.x - w, c.y - w * 0.8f}, {c.x + w, c.y + w * 0.9f}, line, 7.0f * s / 0.40f, 0, thickness);
    for (int k = 1; k <= 3; ++k) {
        float const x = c.x - w + 2.0f * w * static_cast<float>(k) / 4.0f;
        dl->AddLine({x, c.y - w * 0.8f}, {x, c.y - w * 0.2f}, line, thickness * 0.7f);
    }
}

// One gesture of the Biotics card, looping every kBioticLoopS in the box at `c`; `trigger`: the motion needs the left trigger
// (a small "TRIGGER" lamp lights while it's held in the drawing; "TRIGGER + GRIP" for the fist layer).
void DrawBioticGesture(ImDrawList* dl, Fonts const& fonts, int gesture, ImVec2 c, float time, float alpha, bool trigger) {
    float const t = std::fmod(std::max(time, 0.0f), kBioticLoopS) / kBioticLoopS;
    ImU32 const line = WithAlpha(Rgba(226, 244, 250), alpha);
    ImU32 const omni = WithAlpha(kLine, alpha);
    ImU32 const cyan = WithAlpha(kLightChosen, alpha);
    float const thick = 2.4f;
    auto ease = [](float x) { return Ease(std::clamp(x, 0.0f, 1.0f)); };
    float const move = ease((t - 0.30f) / 0.25f);  // 0.30..0.55: the motion
    bool const cast = t > 0.55f && t < 0.85f;
    float const castK = std::clamp((t - 0.55f) / 0.30f, 0.0f, 1.0f);
    bool const fist = BioticFist(gesture);
    int const motion = BioticMotion(gesture);
    auto hand = [&](ImVec2 at, float size) {
        if (fist) {
            FistOutline(dl, at, size, line, thick);
        } else {
            HandOutline(dl, at, size, line, thick);
        }
    };
    if (motion != 3 && fonts.body != nullptr && (trigger || fist)) {
        bool const held = t > 0.12f && t < 0.62f;
        char const* const lamp = fist ? (trigger ? "TRIGGER + GRIP" : "GRIP") : "TRIGGER";
        dl->AddText(fonts.body, 16.0f, {c.x - 84.0f, c.y - 86.0f}, held ? cyan : WithAlpha(omni, 0.55f), lamp);
    }
    switch (motion) {
    case 0: {  // lift: palm up (or a fist) low, raised; the target rises
        ImVec2 const low{c.x - 30.0f, c.y + 58.0f};
        ImVec2 const high{c.x - 30.0f, c.y - 22.0f};
        ImVec2 const palm = Lerp(low, high, move);
        hand(palm, 0.40f);
        if (!fist) dl->AddLine({palm.x - 22.0f, palm.y - 30.0f}, {palm.x + 22.0f, palm.y - 30.0f}, cyan, 2.0f);  // the palm's face, up
        if (t < 0.55f) Arrow(dl, {c.x + 6.0f, c.y + 50.0f}, {c.x + 6.0f, c.y + 6.0f}, omni, 2.0f);
        ImVec2 const mark{c.x + 46.0f, c.y + 34.0f - 56.0f * move};
        Diamond(dl, mark, 12.0f, cast ? cyan : omni, 2.4f);
        dl->AddLine({c.x + 26.0f, c.y + 52.0f}, {c.x + 66.0f, c.y + 52.0f}, WithAlpha(omni, 0.5f), 1.6f);  // the floor it left
        break;
    }
    case 1: {  // push (or a punch): the hand toward the target
        ImVec2 const mark{c.x + 50.0f, c.y - 30.0f};
        ImVec2 const handIn{c.x - 36.0f, c.y + 30.0f};
        ImVec2 const handOut{c.x + 10.0f, c.y - 6.0f};
        ImVec2 const palm = Lerp(handIn, handOut, move);
        hand(palm, 0.50f - 0.14f * move);
        if (t < 0.55f) Arrow(dl, {handIn.x + 30.0f, handIn.y + 30.0f}, {handOut.x + 20.0f, handOut.y + 24.0f}, omni, 2.0f);
        Diamond(dl, {mark.x + 18.0f * castK, mark.y - 10.0f * castK}, 12.0f, cast ? cyan : omni, 2.4f);
        break;
    }
    case 2: {  // pull (or a yank): the arm out, back in; the target comes with it
        ImVec2 const handOut{c.x + 14.0f, c.y - 8.0f};
        ImVec2 const handIn{c.x - 40.0f, c.y + 34.0f};
        ImVec2 const palm = Lerp(handOut, handIn, move);
        hand(palm, 0.36f + 0.14f * move);
        if (t < 0.55f) Arrow(dl, {handOut.x + 24.0f, handOut.y + 26.0f}, {handIn.x + 30.0f, handIn.y + 30.0f}, omni, 2.0f);
        ImVec2 const mark{c.x + 58.0f - 26.0f * move, c.y - 36.0f + 14.0f * move};
        Diamond(dl, mark, 12.0f, cast ? cyan : omni, 2.4f);
        break;
    }
    case 3: {  // shield: the hand to the chest, then the grip; a shell around the body
        ImVec2 const bustCentre{c.x + 10.0f, c.y + 20.0f};
        Bust(dl, bustCentre, omni, 2.0f);
        ImVec2 const start{c.x - 52.0f, c.y + 64.0f};
        ImVec2 const at{bustCentre.x + 6.0f, bustCentre.y + 16.0f};
        ImVec2 const palm = Lerp(start, at, ease(t / 0.30f));
        if (t > 0.42f) {
            FistOutline(dl, palm, 0.38f, line, thick);  // the grip closed
        } else {
            HandOutline(dl, palm, 0.38f, line, thick);
        }
        if (t > 0.48f) {
            float const k = std::clamp((t - 0.48f) / 0.35f, 0.0f, 1.0f);
            dl->AddEllipse({bustCentre.x, bustCentre.y - 4.0f}, ImVec2{60.0f + 8.0f * k, 76.0f + 8.0f * k},
                WithAlpha(kLightChosen, alpha * (1.0f - 0.6f * k)), 0.0f, 40, 3.0f);
        }
        break;
    }
    case 4: {  // slam: palm down (or a fist), high, brought down; the target slams into the floor
        ImVec2 const high{c.x - 30.0f, c.y - 40.0f};
        ImVec2 const low{c.x - 30.0f, c.y + 48.0f};
        ImVec2 const palm = Lerp(high, low, move);
        hand(palm, 0.40f);
        if (!fist) dl->AddLine({palm.x - 22.0f, palm.y + 40.0f}, {palm.x + 22.0f, palm.y + 40.0f}, cyan, 2.0f);  // the palm's face, down
        if (t < 0.55f) Arrow(dl, {c.x + 6.0f, c.y - 36.0f}, {c.x + 6.0f, c.y + 14.0f}, omni, 2.0f);
        float const floorY = c.y + 52.0f;
        ImVec2 const mark{c.x + 46.0f, c.y - 22.0f + (floorY - 12.0f - (c.y - 22.0f)) * move};
        Diamond(dl, mark, 12.0f, cast ? cyan : omni, 2.4f);
        dl->AddLine({c.x + 22.0f, floorY}, {c.x + 70.0f, floorY}, omni, 1.8f);
        if (cast) {
            dl->AddEllipse({mark.x, floorY}, ImVec2{14.0f + 30.0f * castK, 4.0f + 6.0f * castK},
                WithAlpha(kLightChosen, alpha * (1.0f - castK)), 0.0f, 32, 2.0f);
        }
        break;
    }
    default:
        break;
    }
    if (cast && motion != 3) {
        dl->AddCircle({c.x + 46.0f, c.y - 10.0f}, 18.0f + 30.0f * castK, WithAlpha(kLightChosen, alpha * (1.0f - castK)), 32, 1.6f);
    }
}

void DrawBioticsCoach(ImDrawList* dl, Fonts const& fonts, CoachView const& view, float m, float boxRight, float alpha) {
    // The assigned gestures, in the card's order: the open hand's motions, the shield, then the fist's.
    std::array<int, pw::kCoachGestures> const order{0, 1, 2, 4, 3, 5, 6, 7, 8};
    std::vector<int> shown;
    bool anyFist = false;
    for (int const g : order) {
        if (view.biotics[static_cast<std::size_t>(g)].empty()) continue;
        shown.push_back(g);
        anyFist = anyFist || BioticFist(g);
    }
    float const h = static_cast<float>(kHintHeight);
    int const current = shown.empty() ? -1 : shown[static_cast<std::size_t>(view.time / kBioticLoopS) % shown.size()];
    dl->PushClipRect({m + 4.0f, m + 4.0f}, {boxRight - 2.0f, h - m - 4.0f}, true);
    if (current >= 0) DrawBioticGesture(dl, fonts, current, {m + 98.0f, h * 0.5f + 10.0f}, view.time, alpha, view.trigger);
    dl->PopClipRect();

    float const x = boxRight + 26.0f;
    float const right = static_cast<float>(kHintWidth) - m - 22.0f;
    char const* const title = view.tech ? "TECH" : "BIOTICS";
    // The gesture's word on this card: the Tech tile's shield is its armour.
    auto word = [&](int g) { return view.tech && g == 3 ? "ARMOR" : kBioticNames[static_cast<std::size_t>(g)]; };
    dl->AddText(fonts.title, 34.0f, {x, m + 10.0f}, WithAlpha(Rgba(255, 157, 90), alpha), title);
    float const titleWidth = fonts.title->CalcTextSizeA(34.0f, FLT_MAX, 0.0f, title).x;
    ImU32 const orange = WithAlpha(Rgba(255, 157, 90), alpha);
    if (shown.empty()) {
        dl->AddText(fonts.body, 24.0f, {x, m + 60.0f}, WithAlpha(Rgba(226, 238, 244), alpha),
            view.tech ? "No tech power of yours has a gesture." : "No biotic power of yours has a gesture.");
        return;
    }
    if (!anyFist) {
        // One column: each gesture with how it's made and its power.
        dl->AddText(fonts.body, 21.0f, {x + titleWidth + 14.0f, m + 20.0f}, WithAlpha(kLightChosen, alpha),
            view.trigger ? "equipped: hold the left trigger, open hand, and" : "equipped: with your open left hand");
        float const rowH = shown.size() > 4 ? 26.0f : 30.0f;
        float y = m + 56.0f;
        for (int const g : shown) {
            bool const lit = g == current;
            ImU32 const name = WithAlpha(lit ? kLightChosen : Rgba(255, 157, 90), alpha);
            ImU32 const text = WithAlpha(lit ? Rgba(240, 250, 255) : Rgba(200, 214, 222), alpha);
            float const size = rowH - 6.0f;
            dl->AddText(fonts.title, size, {x, y}, name, word(g));
            std::string const how = std::string(kBioticHow[static_cast<std::size_t>(g)]) + (g == 3 && view.trigger ? " (no trigger)" : "");
            dl->AddText(fonts.body, size, {x + 104.0f, y}, text, how.c_str());
            std::string const& power = view.biotics[static_cast<std::size_t>(g)];
            float const powerWidth = fonts.body->CalcTextSizeA(size, FLT_MAX, 0.0f, power.c_str()).x;
            dl->AddText(fonts.body, size, {right - powerWidth, y}, name, power.c_str());
            y += rowH;
        }
        return;
    }
    // Two columns, the open hand's and the fist's, each gesture with its power; the header says how the one drawn is made.
    bool const shield = current == 3;  // the shield is made without the trigger
    std::string const header = std::string(view.trigger && !shield ? "hold the left trigger. " : "") +
                               word(current) + ": " + kBioticHow[static_cast<std::size_t>(current)] +
                               (view.trigger && shield ? " (no trigger)" : "");
    dl->AddText(fonts.body, 20.0f, {x + titleWidth + 14.0f, m + 21.0f}, WithAlpha(kLightChosen, alpha), header.c_str());
    float const columnW = (right - x - 24.0f) * 0.5f;
    for (int column = 0; column < 2; ++column) {
        float const cx = x + static_cast<float>(column) * (columnW + 24.0f);
        dl->AddText(fonts.body, 17.0f, {cx, m + 56.0f}, WithAlpha(Rgba(150, 190, 214), alpha), column == 0 ? "OPEN HAND" : "FIST (GRIP TOO)");
        float y = m + 78.0f;
        for (int const g : shown) {
            if (BioticFist(g) != (column == 1)) continue;
            bool const lit = g == current;
            ImU32 const name = WithAlpha(lit ? kLightChosen : Rgba(255, 157, 90), alpha);
            dl->AddText(fonts.title, 20.0f, {cx, y}, lit ? name : orange, word(g));
            std::string const& power = view.biotics[static_cast<std::size_t>(g)];
            float const powerWidth = fonts.body->CalcTextSizeA(20.0f, FLT_MAX, 0.0f, power.c_str()).x;
            dl->AddText(fonts.body, 20.0f, {cx + columnW - powerWidth, y}, WithAlpha(lit ? kLightChosen : Rgba(226, 238, 244), alpha),
                power.c_str());
            y += 23.0f;
        }
    }
}

}  // namespace

void DrawWheel(ImDrawList* dl, Fonts const& fonts, WheelView const& view) {
    int const count = static_cast<int>(view.entries.size());
    if (count == 0 || fonts.label == nullptr) {
        return;
    }
    float const open = Ease(view.open);
    float const alpha = std::clamp(view.open * 1.6f, 0.0f, 1.0f);
    float const spread = 0.55f + 0.45f * open;  // the tiles fly out from the palm as it opens
    std::vector<float> const angles =
        view.angles.size() == static_cast<std::size_t>(count) ? view.angles : pw::Angles(count, view.layout);
    pw::TileSettings tile = view.tile;
    tile.halfWidthDeg = view.halfWidthDeg > 0.0f ? view.halfWidthDeg : pw::HalfWidthDeg(count, view.tile, view.layout);
    float const middle = (tile.innerRadius + tile.outerRadius) * 0.5f;

    // Each tile's place.
    std::vector<TileDraw> tiles;
    tiles.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        TileDraw t;
        t.index = i;
        t.angle = angles[static_cast<std::size_t>(i)];
        t.chosen = i == view.selected;
        bool const weapon = view.entries[static_cast<std::size_t>(i)].weapon;
        float const grow = t.chosen ? Ease(view.selectedFor / 0.18f) : 0.0f;
        t.scale = 1.0f + (weapon ? 0.06f : 0.10f) * grow;  // a weapon grows less: it sits nearer the canvas's edge
        t.push = (weapon ? 6.0f : 16.0f * std::clamp(view.scale, 0.3f, 1.0f)) * grow;
        t.middle = middle;
        pw::TileSettings own = tile;  // the squad's wheel: each side's own width, each row's own ring
        auto const at = static_cast<std::size_t>(i);
        if (view.halfWidths.size() == static_cast<std::size_t>(count)) {
            own.halfWidthDeg = view.halfWidths[at];
        }
        if (view.innerRadii.size() == static_cast<std::size_t>(count) && view.outerRadii.size() == static_cast<std::size_t>(count) &&
            view.outerRadii[at] > view.innerRadii[at] + 20.0f) {
            own.innerRadius = view.innerRadii[at];
            own.outerRadius = view.outerRadii[at];
            t.middle = (own.innerRadius + own.outerRadius) * 0.5f;
        }
        t.halfWidthDeg = own.halfWidthDeg;
        t.depth = own.outerRadius - own.innerRadius;
        pw::Strip const base = pw::TileStrip(t.angle, own);
        t.strip = pw::Transformed(pw::Transformed(base, t.angle, t.middle, t.scale, t.push), t.angle, 0.0f, spread, 0.0f);
        t.centre = (t.middle + t.push) * spread;
        tiles.push_back(std::move(t));
    }

    // The omni-tool projecting the wheel (the user, 2026-11-05: not "a flat line going through the middle"; 2026-11-06: not static,
    // and "actually connect to the omni-tool"): the light comes from the display on Shepard's hand where the eye sees it on the
    // wheel (view.source, which moves with the hand every frame), else from the wheel's gap where the forearm comes in. A soft
    // cone of light to each tile's inner edge, bands of it shimmering across, thin rays along its sides; pulses running out along
    // each cone to its tile (faster and brighter to the chosen one); specks of dust drifting out; at the source a hot core that
    // breathes and flickers inside two slowly turning rings of arcs (the omni-tool's hologram), flaring when the pick changes.
    ImVec2 const uv = ImGui::GetFontTexUvWhitePixel();
    float const time = view.time;
    float const ringScale = std::clamp(view.scale, 0.3f, 1.0f);
    ImVec2 emitter =
        ToCanvas(view.source ? *view.source : Mul(Dir(view.layout.gapCentreDeg), (tile.outerRadius * spread + 30.0f) * ringScale));
    emitter.x = std::clamp(emitter.x, 24.0f, static_cast<float>(kCanvas) - 24.0f);
    emitter.y = std::clamp(emitter.y, 24.0f, static_cast<float>(kCanvas) - 24.0f);
    float const flicker = 0.90f + 0.10f * std::sin(time * 23.0f) * std::sin(time * 7.3f + 1.1f);
    auto triangle = [&](ImVec2 a, ImVec2 b, ImVec2 c, ImU32 ca, ImU32 cb, ImU32 cc) {
        dl->PrimReserve(3, 3);
        ImDrawIdx const base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
        dl->PrimWriteVtx(a, uv, ca);
        dl->PrimWriteVtx(b, uv, cb);
        dl->PrimWriteVtx(c, uv, cc);
        dl->PrimWriteIdx(base);
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
    };
    auto quad = [&](ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d, ImU32 inner, ImU32 outer) {  // a, b at the inner edge; c, d outer
        triangle(a, b, c, inner, inner, outer);
        triangle(a, c, d, inner, outer, outer);
    };
    for (TileDraw const& t : tiles) {
        if (view.entries[static_cast<std::size_t>(t.index)].weapon) {
            continue;  // the light reaches the powers; the weapons sit on their rail beyond
        }
        ImU32 const light = t.chosen ? kLightChosen : kLight;
        bool const enabled = view.entries[static_cast<std::size_t>(t.index)].enabled;
        float const strength = (t.chosen ? 0.30f : 0.20f) * alpha * (enabled ? 1.0f : 0.5f) * flicker;
        ImVec2 const left = ToCanvas(t.strip.inner.front());
        ImVec2 const right = ToCanvas(t.strip.inner.back());
        auto along = [&](ImVec2 edge, float k) {  // a point k of the way from the source to the tile, as handOut as the light reaches
            return ImVec2{emitter.x + (edge.x - emitter.x) * k * open, emitter.y + (edge.y - emitter.y) * k * open};
        };
        auto across = [&](float u) { return ImVec2{left.x + (right.x - left.x) * u, left.y + (right.y - left.y) * u}; };
        // The cone in five bands across, each breathing on its own: the light shimmers.
        constexpr int kBands = 5;
        for (int b = 0; b < kBands; ++b) {
            float const u0 = static_cast<float>(b) / kBands;
            float const u1 = static_cast<float>(b + 1) / kBands;
            float const shimmer = 0.70f + 0.30f * std::sin(time * (1.7f + 0.4f * static_cast<float>(b)) + static_cast<float>(t.index * 5 + b) * 1.3f);
            triangle(emitter, along(across(u0), 1.0f), along(across(u1), 1.0f), WithAlpha(light, strength * shimmer),
                WithAlpha(light, strength * shimmer * 0.25f), WithAlpha(light, strength * shimmer * 0.25f));
        }
        dl->AddLine(emitter, along(left, 1.0f), WithAlpha(light, strength * 1.4f), 1.0f);
        dl->AddLine(emitter, along(right, 1.0f), WithAlpha(light, strength * 1.4f), 1.0f);
        // Pulses running out to the tile: a soft band of light (rising over its back, falling over its front) that dims as it
        // nears the tile.
        int const pulses = t.chosen ? 2 : 1;
        float const speed = t.chosen ? 1.1f : 0.45f;
        for (int p = 0; p < pulses; ++p) {
            float const peak = std::fmod(time * speed + static_cast<float>(t.index) * 0.37f + static_cast<float>(p) / pulses, 1.0f);
            float const back = std::max(0.0f, peak - 0.16f);
            float const front = std::min(1.0f, peak + 0.06f);
            float const glow = strength * (t.chosen ? 2.0f : 1.4f) * (1.0f - 0.6f * peak) * std::min(1.0f, peak * 6.0f);
            quad(along(left, back), along(right, back), along(right, peak), along(left, peak), WithAlpha(light, 0.0f), WithAlpha(light, glow));
            quad(along(left, front), along(right, front), along(right, peak), along(left, peak), WithAlpha(light, 0.0f), WithAlpha(light, glow));
        }
        // Dust: a fixed scatter per tile, drifting outward along the light and fading as it goes.
        for (int k = 0; k < 18; ++k) {
            float const seed = static_cast<float>(t.index * 131 + k * 37);
            float const u = std::fmod(seed * 0.6180339f, 1.0f);
            float const out = std::fmod(seed * 0.4142135f + time * (0.05f + 0.03f * u), 1.0f);
            dl->AddCircleFilled(along(across(u), 0.12f + 0.83f * out), 1.0f + 1.2f * std::fmod(seed * 0.7071f, 1.0f),
                WithAlpha(light, alpha * 0.55f * (1.0f - out)), 6);
        }
    }
    // The source: a hot core that breathes, in a soft halo, two rings of arcs turning opposite ways, and a flare at each new pick.
    // (Drawn at the wheel's scale: the same size in the room on the squad's wider wheel with weapons.)
    float const es = ringScale;
    float const breathe = 0.5f + 0.5f * std::sin(time * 3.1f);
    dl->AddCircleFilled(emitter, (30.0f + 5.0f * breathe) * es, WithAlpha(kEmitter, alpha * (0.08f + 0.05f * breathe)), 32);
    dl->AddCircleFilled(emitter, 14.0f * es, WithAlpha(kEmitter, alpha * 0.35f * flicker), 24);
    dl->AddCircleFilled(emitter, (4.5f + 1.0f * breathe) * es, WithAlpha(Rgba(255, 240, 220), alpha), 16);
    for (int ring = 0; ring < 2; ++ring) {
        float const radius = (ring == 0 ? 21.0f : 33.0f) * es;
        int const arcs = ring == 0 ? 3 : 6;
        float const turn = time * (ring == 0 ? 0.9f : -0.55f);
        float const length = (ring == 0 ? 0.55f : 0.30f) * 2.0f * kPi / static_cast<float>(arcs);
        for (int a = 0; a < arcs; ++a) {
            float const start = turn + static_cast<float>(a) * 2.0f * kPi / static_cast<float>(arcs);
            dl->PathArcTo(emitter, radius * (0.6f + 0.4f * open), start, start + length, 10);
            dl->PathStroke(WithAlpha(kEmitter, alpha * (ring == 0 ? 0.55f : 0.30f) * flicker), 0, ring == 0 ? 1.6f : 1.1f);
        }
    }
    if (view.selected >= 0 && view.selectedFor < 0.30f) {
        float const k = std::clamp(view.selectedFor / 0.30f, 0.0f, 1.0f);
        dl->AddCircle(emitter, (8.0f + 46.0f * Ease(k)) * es, WithAlpha(kLightChosen, alpha * (1.0f - k) * 0.8f), 40, 2.0f);
    }

    // The weapons' rail (the squad's wheel, 2026-12-03): a thin steel arc just inside each side's weapons, with a dot at each end,
    // so the band reads as its own rack apart from the powers' light.
    {
        struct Run {
            float from = 0.0f, to = 0.0f, radius = 0.0f;
        };
        std::vector<Run> runs;
        float last = 0.0f;
        float lastHalf = 0.0f;
        for (TileDraw const& t : tiles) {
            if (!view.entries[static_cast<std::size_t>(t.index)].weapon) {
                continue;
            }
            float const r = t.middle * spread - t.depth * 0.5f * spread - 9.0f;
            float a = t.angle;
            if (!runs.empty()) {
                while (a - last > 180.0f) a -= 360.0f;  // unwrapped against the run's last
                while (a - last < -180.0f) a += 360.0f;
            }
            if (runs.empty() || std::abs(a - last) > lastHalf + t.halfWidthDeg + 10.0f) {
                runs.push_back({a - t.halfWidthDeg - 3.0f, a + t.halfWidthDeg + 3.0f, r});
            } else {
                runs.back().from = std::min(runs.back().from, a - t.halfWidthDeg - 3.0f);
                runs.back().to = std::max(runs.back().to, a + t.halfWidthDeg + 3.0f);
            }
            last = a;
            lastHalf = t.halfWidthDeg;
        }
        ImU32 const rail = WithAlpha(Rgba(186, 212, 232, 150), alpha);
        for (Run const& run : runs) {
            // Canvas y is down: the arc's angles negated.
            dl->PathArcTo(kCentre, run.radius, -run.to * kPi / 180.0f, -run.from * kPi / 180.0f, 48);
            dl->PathStroke(rail, 0, 1.4f);
            dl->AddCircleFilled(ToCanvas(Mul(Dir(run.from), run.radius)), 3.0f, rail, 10);
            dl->AddCircleFilled(ToCanvas(Mul(Dir(run.to), run.radius)), 3.0f, rail, 10);
        }
    }

    // The tiles, the chosen one last (on top).
    auto tileOf = [&](TileDraw const& t) {
        Entry const& entry = view.entries[static_cast<std::size_t>(t.index)];
        if (entry.weapon) {
            DrawWeaponTile(dl, fonts, entry, t, alpha);
        } else {
            DrawTile(dl, fonts, view, entry, t, alpha);
        }
    };
    for (TileDraw const& t : tiles) {
        if (!t.chosen) {
            tileOf(t);
        }
    }
    for (TileDraw const& t : tiles) {
        if (t.chosen) {
            tileOf(t);
            // An order refused (cooling down, no target): the chosen tile's outline flashes red.
            if (view.refusedFor < 0.5f) {
                std::vector<pw::Vec2> const outline = pw::Outline(t.strip);
                std::vector<ImVec2> points;
                points.reserve(outline.size());
                for (pw::Vec2 const& p : outline) {
                    points.push_back(ToCanvas(p));
                }
                float const fade = 1.0f - std::clamp(view.refusedFor / 0.5f, 0.0f, 1.0f);
                dl->AddPolyline(points.data(), static_cast<int>(points.size()), WithAlpha(Rgba(255, 64, 48), alpha * fade), ImDrawFlags_Closed,
                    5.0f);
            }
        }
    }
    // The squad's wheel: each side's squadmate at its top corner, over a short rule.
    if (fonts.title != nullptr) {
        for (int s = 0; s < 2; ++s) {
            std::string const& name = view.sideNames[static_cast<std::size_t>(s)];
            if (name.empty()) {
                continue;
            }
            std::string const text = Upper(name);
            float const kSize = 46.0f * ringScale;  // the same size in the room on the wider wheel with weapons
            float const width = fonts.title->CalcTextSizeA(kSize, FLT_MAX, 0.0f, text.c_str()).x;
            float const x = s == 0 ? 44.0f : static_cast<float>(kCanvas) - 44.0f - width;
            dl->AddText(fonts.title, kSize, {x, 30.0f}, WithAlpha(Rgba(255, 157, 90), alpha), text.c_str());
            float const rule = 160.0f * ringScale;
            float const ruleFrom = s == 0 ? x : x + width - rule;
            dl->AddLine({ruleFrom, 30.0f + 54.0f * ringScale}, {ruleFrom + rule, 30.0f + 54.0f * ringScale}, WithAlpha(kLine, alpha * 0.8f), 2.0f);
        }
    }
}

void DrawWatch(ImDrawList* dl, WatchView const& view) {
    // The omni-tool's wrist segment (the owner, 2026-12-03: "borrow the design language from the Omni tool and just do like almost
    // the wrist segment"), drawn from ME1's own gauntlet (`mevr omnitool on`, the fake headset's shot that day): gold hard-light
    // slabs along the forearm with hot orange edges and grooves, and the upright oval ring that stands off the back of the
    // wrist, its band panelled, its inside a dark glass of circuit cells with sparks of light, the wheel's light leaving from its
    // hot core. The canvas's up is the forearm toward the elbow; the ring lies across it.
    float const s = static_cast<float>(kWatchCanvas);
    ImVec2 const c{s * 0.5f, s * 0.55f};
    float const open = Ease(view.open);
    float const alpha = std::clamp(view.open * 1.6f, 0.0f, 1.0f);
    float const time = view.time;
    float const flicker = 0.88f + 0.12f * std::sin(time * 23.0f) * std::sin(time * 7.3f + 1.1f);
    float const breathe = 0.5f + 0.5f * std::sin(time * 3.1f);
    ImU32 const gold = Rgba(236, 156, 46, 120);   // the slabs' and the band's hard light
    ImU32 const edge = Rgba(255, 186, 92);        // their hot edges
    ImU32 const hot = Rgba(255, 236, 190);        // sparks and the core
    ImU32 const glassIn = Rgba(34, 14, 4, 205);   // the ring's dark inside

    // The slabs: two long plates along the forearm under the ring, their ends cut at an angle, grooves along them.
    for (int side = -1; side <= 1; side += 2) {
        float const sx = static_cast<float>(side);
        float const xIn = c.x + sx * s * 0.05f;
        float const xOut = c.x + sx * s * 0.27f;
        float const top = s * 0.04f;
        float const bottom = s * 0.97f;
        std::array<ImVec2, 4> const slab{ImVec2{xIn, top + 18.0f}, ImVec2{xOut, top}, ImVec2{xOut, bottom - 22.0f}, ImVec2{xIn, bottom}};
        dl->AddConvexPolyFilled(slab.data(), 4, WithAlpha(gold, alpha * 0.55f));
        dl->AddPolyline(slab.data(), 4, WithAlpha(edge, alpha * 0.75f), ImDrawFlags_Closed, 1.6f);
        for (int g = 1; g <= 2; ++g) {
            float const x = xIn + (xOut - xIn) * static_cast<float>(g) / 3.0f;
            dl->AddLine({x, top + 20.0f}, {x, bottom - 24.0f}, WithAlpha(edge, alpha * 0.30f), 1.0f);
        }
    }

    // The ring: an oval band across the arm, opening up with the wheel.
    auto oval = [&](float rx, float ry, std::array<ImVec2, 40>& points) {
        for (std::size_t i = 0; i < points.size(); ++i) {
            float const a = static_cast<float>(i) * 2.0f * kPi / static_cast<float>(points.size());
            points[i] = {c.x + std::cos(a) * rx, c.y + std::sin(a) * ry};
        }
    };
    float const grow = 0.65f + 0.35f * open;
    float const rx = s * 0.43f * grow;
    float const ry = s * 0.27f * grow;
    float const band = s * 0.075f * grow;
    std::array<ImVec2, 40> outer{};
    std::array<ImVec2, 40> inner{};
    oval(rx, ry, outer);
    oval(rx - band, ry - band, inner);
    dl->AddConvexPolyFilled(outer.data(), static_cast<int>(outer.size()), WithAlpha(gold, alpha));
    dl->AddConvexPolyFilled(inner.data(), static_cast<int>(inner.size()), WithAlpha(glassIn, alpha));
    dl->AddPolyline(outer.data(), static_cast<int>(outer.size()), WithAlpha(edge, alpha), ImDrawFlags_Closed, 2.4f);
    dl->AddPolyline(inner.data(), static_cast<int>(inner.size()), WithAlpha(edge, alpha * 0.85f), ImDrawFlags_Closed, 1.6f);
    // The band's panels: a cut every few points, a brighter mark on every other panel.
    for (std::size_t i = 0; i < outer.size(); i += 5) {
        dl->AddLine(inner[i], outer[i], WithAlpha(edge, alpha * 0.55f), 1.2f);
        if ((i / 5) % 2 == 0) {
            std::size_t const j = (i + 2) % outer.size();
            ImVec2 const m{(inner[j].x + outer[j].x) * 0.5f, (inner[j].y + outer[j].y) * 0.5f};
            dl->AddCircleFilled(m, 2.2f, WithAlpha(hot, alpha * (0.5f + 0.5f * flicker)), 8);
        }
    }

    // Inside: rows of circuit cells, lit in turn, and sparks.
    float const irx = rx - band - 6.0f;
    float const iry = ry - band - 6.0f;
    for (int row = -2; row <= 2; ++row) {
        float const y = c.y + static_cast<float>(row) * iry * 0.36f;
        float const span = irx * std::sqrt(std::max(0.0f, 1.0f - std::pow(static_cast<float>(row) * 0.36f, 2.0f))) - 4.0f;
        int const cells = std::max(1, static_cast<int>(span * 2.0f / 16.0f));
        for (int k = 0; k < cells; ++k) {
            float const x = c.x - span + (static_cast<float>(k) + 0.5f) * span * 2.0f / static_cast<float>(cells);
            float const lit = 0.5f + 0.5f * std::sin(time * 2.3f + static_cast<float>(k) * 1.7f + static_cast<float>(row) * 2.9f);
            dl->AddRect({x - 5.5f, y - 3.0f}, {x + 5.5f, y + 3.0f}, WithAlpha(edge, alpha * (0.12f + 0.30f * lit)), 0.0f, 0, 1.0f);
        }
    }
    for (int k = 0; k < 7; ++k) {
        float const phase = time * (1.3f + 0.21f * static_cast<float>(k)) + static_cast<float>(k) * 2.4f;
        float const life = 0.5f + 0.5f * std::sin(phase * 2.0f);
        ImVec2 const p{c.x + std::sin(phase * 0.7f + static_cast<float>(k)) * irx * 0.8f, c.y + std::cos(phase * 0.53f + static_cast<float>(k) * 1.3f) * iry * 0.7f};
        dl->AddCircleFilled(p, 1.5f + 2.5f * life, WithAlpha(hot, alpha * life * 0.8f), 8);
    }

    // The core the wheel's light leaves from; it takes the chosen tile's tint, flares at a new pick.
    ImU32 const core = view.chosen ? Mix(kEmitter, kLightChosen, 0.45f) : kEmitter;
    float const r = iry * 0.62f;
    dl->AddCircleFilled(c, r, WithAlpha(Rgba(255, 150, 60), alpha * (0.18f + 0.08f * breathe)), 28);
    for (int a = 0; a < 3; ++a) {
        float const start = time * 1.2f + static_cast<float>(a) * 2.0f * kPi / 3.0f;
        dl->PathArcTo(c, r * 0.80f, start, start + 1.2f, 10);
        dl->PathStroke(WithAlpha(core, alpha * 0.8f * flicker), 0, 2.0f);
    }
    dl->AddCircleFilled(c, r * 0.42f, WithAlpha(core, alpha * 0.55f * flicker), 20);
    dl->AddCircleFilled(c, r * (0.20f + 0.04f * breathe), WithAlpha(hot, alpha), 14);
    if (view.sincePick < 0.30f) {
        float const k = std::clamp(view.sincePick / 0.30f, 0.0f, 1.0f);
        dl->AddCircle(c, r * (0.4f + 2.0f * Ease(k)), WithAlpha(kLightChosen, alpha * (1.0f - k) * 0.9f), 32, 2.4f);
    }
}

void DrawHint(ImDrawList* dl, Fonts const& fonts, HintView const& view) {
    float const alpha = std::clamp(view.open, 0.0f, 1.0f);
    if (alpha <= 0.0f || fonts.title == nullptr) {
        return;
    }
    float const w = static_cast<float>(kHintWidth);
    float const h = static_cast<float>(kHintHeight);
    float const m = 14.0f;  // margin for the glow
    float const cut = 26.0f;
    std::array<ImVec2, 6> const card{ImVec2{m + cut, m}, ImVec2{w - m, m}, ImVec2{w - m, h - m - cut}, ImVec2{w - m - cut, h - m},
        ImVec2{m, h - m}, ImVec2{m, m + cut}};
    // The game's panel: deep indigo with fine scanlines, a thin cyan frame with 45-degree corners.
    dl->AddConvexPolyFilled(card.data(), 6, WithAlpha(Rgba(4, 14, 52, 222), alpha));
    for (float y = m + 2.5f; y < h - m - 1.0f; y += 3.0f) {
        float const x0 = y < m + cut ? m + cut - (y - m) : m;
        float const x1 = y > h - m - cut ? w - m - (y - (h - m - cut)) : w - m;
        dl->AddLine({x0 + 1.0f, y}, {x1 - 1.0f, y}, WithAlpha(Rgba(150, 200, 240, 14), alpha), 1.0f);
    }
    dl->AddPolyline(card.data(), 6, WithAlpha(kLine, alpha), ImDrawFlags_Closed, 2.0f);

    // The hand, in a box of its own.
    float const boxRight = m + 150.0f;
    dl->AddLine({boxRight, m + 22.0f}, {boxRight, h - m - 22.0f}, WithAlpha(kLine, alpha * 0.6f), 1.6f);
    HandOutline(dl, {m + 76.0f, h * 0.5f + 18.0f}, 1.15f, WithAlpha(Rgba(226, 244, 250), alpha), 2.6f);

    float const x = boxRight + 26.0f;
    dl->AddText(fonts.title, 40.0f, {x, m + 14.0f}, WithAlpha(Rgba(255, 157, 90), alpha), view.title.c_str());
    float y = m + 64.0f;
    for (std::string const& text : view.lines) {
        dl->AddText(fonts.body, 31.0f, {x, y}, WithAlpha(Rgba(226, 238, 244), alpha), text.c_str());
        y += 38.0f;
    }
}

void DrawCoach(ImDrawList* dl, Fonts const& fonts, CoachView const& view) {
    float const alpha = std::clamp(view.open, 0.0f, 1.0f);
    if (alpha <= 0.0f || fonts.title == nullptr) {
        return;
    }
    // The hint card's panel: deep indigo with fine scanlines, a thin frame with 45-degree corners.
    float const w = static_cast<float>(kHintWidth);
    float const h = static_cast<float>(kHintHeight);
    float const m = 14.0f;
    float const cut = 26.0f;
    std::array<ImVec2, 6> const card{ImVec2{m + cut, m}, ImVec2{w - m, m}, ImVec2{w - m, h - m - cut}, ImVec2{w - m - cut, h - m},
        ImVec2{m, h - m}, ImVec2{m, m + cut}};
    dl->AddConvexPolyFilled(card.data(), 6, WithAlpha(Rgba(4, 14, 52, 222), alpha));
    for (float y = m + 2.5f; y < h - m - 1.0f; y += 3.0f) {
        float const x0 = y < m + cut ? m + cut - (y - m) : m;
        float const x1 = y > h - m - cut ? w - m - (y - (h - m - cut)) : w - m;
        dl->AddLine({x0 + 1.0f, y}, {x1 - 1.0f, y}, WithAlpha(Rgba(150, 200, 240, 14), alpha), 1.0f);
    }
    dl->AddPolyline(card.data(), 6, WithAlpha(kLine, alpha), ImDrawFlags_Closed, 2.0f);

    // The gesture, moving, in its box.
    float const boxRight = m + 190.0f;
    dl->AddLine({boxRight, m + 22.0f}, {boxRight, h - m - 22.0f}, WithAlpha(kLine, alpha * 0.6f), 1.6f);
    if (view.coach == pw::Coach::Biotics) {
        DrawBioticsCoach(dl, fonts, view, m, boxRight, alpha);
        return;
    }
    dl->PushClipRect({m + 4.0f, m + 4.0f}, {boxRight - 2.0f, h - m - 4.0f}, true);
    DrawGesture(dl, view.coach, {m + 98.0f, h * 0.5f + 6.0f}, view.time, alpha);
    dl->PopClipRect();

    // The power's name (the game's capitals), what it is, and how to cast it.
    float const x = boxRight + 26.0f;
    std::string const name = Upper(view.name);
    dl->AddText(fonts.title, 40.0f, {x, m + 14.0f}, WithAlpha(Rgba(255, 157, 90), alpha), name.c_str());
    float const nameWidth = fonts.title->CalcTextSizeA(40.0f, FLT_MAX, 0.0f, name.c_str()).x;
    dl->AddText(fonts.body, 26.0f, {x + nameWidth + 16.0f, m + 24.0f}, WithAlpha(kLightChosen, alpha), "equipped");
    pw::CoachText const how = pw::CoachLines(view.coach);
    dl->AddText(fonts.body, 31.0f, {x, m + 70.0f}, WithAlpha(Rgba(226, 238, 244), alpha), how.line1);
    dl->AddText(fonts.body, 31.0f, {x, m + 108.0f}, WithAlpha(Rgba(226, 238, 244), alpha), how.line2);
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    dl->AddText(fonts.body, 20.0f, {x, m + 158.0f}, WithAlpha(kLightChosen, alpha), pw::kControlsCoachSequel);
#else
    dl->AddText(fonts.body, 20.0f, {x, m + 158.0f}, WithAlpha(kLightChosen, alpha), pw::kControlsCoach);
#endif
}

void DrawArm(ImDrawList* dl, Fonts const& fonts, ArmView const& view) {
    // The concept's colours: biotics' violet (the deep pill, the edge, the lit arc), the Tech tile's in the omni-tool's orange.
    ImU32 const deep = view.tech ? Rgba(26, 12, 4, 238) : Rgba(14, 8, 34, 238);  // nearly opaque: the snow showed through at 205
    ImU32 const edge = view.tech ? Rgba(240, 150, 75, 210) : Rgba(150, 120, 255, 210);
    ImU32 const lit = view.tech ? Rgba(255, 180, 90) : Rgba(160, 135, 255);
    ImU32 const hot = view.tech ? Rgba(255, 232, 190) : Rgba(222, 214, 255);
    ImU32 const dim = view.tech ? Rgba(120, 60, 22, 150) : Rgba(70, 55, 140, 150);
    ImU32 const halo = view.tech ? Rgba(255, 140, 50, 46) : Rgba(130, 90, 255, 46);
    ImU32 const text = Rgba(248, 246, 255);
    float const w = kArmBadgeWM * view.pxPerM;
    float const h = kArmBadgeHM * view.pxPerM;
    for (ArmBadge const& b : view.badges) {
        float const ready = b.cooldown <= 0.001f ? 1.0f : 0.0f;
        float const breathe = ready > 0.0f ? 0.85f + 0.15f * std::sin(view.time * 4.0f) : 1.0f;
        float const a = view.alpha * (b.enabled ? 1.0f : 0.55f);
        ImVec2 const min{b.at.x - w * 0.5f, b.at.y - h * 0.5f};
        ImVec2 const max{b.at.x + w * 0.5f, b.at.y + h * 0.5f};
        float const round = h * 0.5f;
        // A soft halo (the glow pass blooms it), the pill, its edge.
        dl->AddRectFilled({min.x - h * 0.18f, min.y - h * 0.18f}, {max.x + h * 0.18f, max.y + h * 0.18f}, WithAlpha(halo, a * breathe),
            round + h * 0.18f);
        dl->AddRectFilled(min, max, WithAlpha(deep, a), round);
        dl->AddRect(min, max, WithAlpha(ready > 0.0f ? hot : edge, a * breathe), round, 0, ready > 0.0f ? 2.6f : 1.8f);
        // The power's icon at the left end.
        float const iconSize = h * 0.78f;
        ImVec2 const iconCentre{min.x + round + h * 0.06f, b.at.y};
        if (b.icon != 0) {
            dl->AddImage(b.icon, {iconCentre.x - iconSize * 0.5f, iconCentre.y - iconSize * 0.5f},
                {iconCentre.x + iconSize * 0.5f, iconCentre.y + iconSize * 0.5f}, {0.0f, 0.0f}, {1.0f, 1.0f}, WithAlpha(Rgba(255, 255, 255), a));
        }
        // The arc at the right end: a C round its end, lit from the bottom as far as it has recharged.
        float const r = h * 0.34f;
        ImVec2 const arcCentre{max.x - round, b.at.y};
        float const from = -110.0f * kPi / 180.0f;
        float const span = 220.0f * kPi / 180.0f;
        dl->PathArcTo(arcCentre, r, from, from + span, 28);
        dl->PathStroke(WithAlpha(dim, a), 0, h * 0.09f);
        float const charged = 1.0f - std::clamp(b.cooldown, 0.0f, 1.0f);
        if (charged > 0.0f) {
            // Filling from the bottom up (the arc's +110 degrees end).
            dl->PathArcTo(arcCentre, r, from + span * (1.0f - charged), from + span, 28);
            dl->PathStroke(WithAlpha(ready > 0.0f ? hot : lit, a * breathe), 0, h * 0.11f);
        }
        // The timer between them.
        if (!b.timer.empty() && fonts.title != nullptr) {
            float const size = ready > 0.0f ? h * 0.36f : h * 0.46f;
            ImVec2 const extent = fonts.title->CalcTextSizeA(size, FLT_MAX, 0.0f, b.timer.c_str());
            float const left = iconCentre.x + iconSize * 0.5f + h * 0.12f;
            float const right = arcCentre.x - r - h * 0.14f;
            float const x = std::max(left, 0.5f * (left + right) - extent.x * 0.5f);
            dl->AddText(fonts.title, size, {std::floor(x), std::floor(b.at.y - extent.y * 0.5f)},
                WithAlpha(ready > 0.0f ? hot : text, a), b.timer.c_str());
        }
    }
}

void DrawSelfTarget(ImDrawList* dl, pw::SelfView const& view) {
    bool const flash = view.confirmation != pw::Confirmation::None && view.confirmationFor < pw::kConfirmationFlashS;
    if (view.look == pw::SelfLook::Hidden && !flash) {
        return;
    }
    bool const red = flash && view.confirmation == pw::Confirmation::Refused;
    bool const cyan = flash || view.look == pw::SelfLook::InRange;
    float const alpha = flash ? 1.0f : view.look == pw::SelfLook::Faint ? 0.22f : 0.75f;
    ImU32 const colour = WithAlpha(red ? Rgba(255, 65, 65) : cyan ? Rgba(98, 235, 255) : Rgba(255, 157, 90), alpha);
    ImVec2 const c{128.0f, 128.0f};
    dl->AddCircle(c, 59.0f, colour, 64, 2.5f);
    dl->AddCircle(c, 47.0f, WithAlpha(colour, 0.4f), 64, 1.5f);
    if (!flash) {
        dl->AddLine({116.0f, 128.0f}, {140.0f, 128.0f}, colour, 2.0f);
        dl->AddLine({128.0f, 116.0f}, {128.0f, 140.0f}, colour, 2.0f);
    }
    float const progress = std::clamp(view.progress, 0.0f, 1.0f);
    if (progress > 0.0f) {
        dl->PathArcTo(c, 68.0f, -1.5707963f, -1.5707963f + progress * 6.2831853f, 64);
        dl->PathStroke(colour, 0, 7.0f);
    }
    if (flash) {
        float const t = std::clamp(view.confirmationFor / pw::kConfirmationFlashS, 0.0f, 1.0f);
        dl->AddCircle(c, 64.0f + t * 45.0f, WithAlpha(colour, 1.0f - t), 64, 5.0f);
        if (red) {
            dl->AddLine({111.0f, 111.0f}, {145.0f, 145.0f}, colour, 4.0f);
            dl->AddLine({145.0f, 111.0f}, {111.0f, 145.0f}, colour, 4.0f);
        } else {
            dl->AddLine({109.0f, 132.0f}, {123.0f, 145.0f}, colour, 4.0f);
            dl->AddLine({123.0f, 145.0f}, {150.0f, 112.0f}, colour, 4.0f);
        }
    }
}

void DrawConfirmation(ImDrawList* dl, Fonts const& fonts, pw::SelfView const& view) {
    if (view.confirmation == pw::Confirmation::None || fonts.label == nullptr || fonts.body == nullptr) {
        return;
    }
    float const alpha = std::clamp((pw::kConfirmationS - view.confirmationFor) / 0.2f, 0.0f, 1.0f);
    bool const ok = view.confirmation == pw::Confirmation::Success;
    ImU32 const colour = WithAlpha(ok ? Rgba(98, 235, 255) : Rgba(255, 90, 80), alpha);
    dl->AddRectFilled({14.0f, 14.0f}, {906.0f, 196.0f}, WithAlpha(Rgba(4, 14, 40, 220), alpha), 12.0f);
    dl->AddRect({14.0f, 14.0f}, {906.0f, 196.0f}, colour, 12.0f, 0, 2.0f);
    std::string const name = fonts.gameFont ? Upper(view.name) : std::string(view.name);
    float const measured = fonts.label->CalcTextSizeA(48.0f, FLT_MAX, 0.0f, name.c_str()).x;
    float const size = measured > 820.0f ? 48.0f * 820.0f / measured : 48.0f;
    dl->AddText(fonts.label, size, {42.0f, 38.0f}, colour, name.c_str());
    dl->AddText(fonts.body, 38.0f, {42.0f, 116.0f}, colour, ok ? "Activated" : view.reason);
}

void DrawLock(ImDrawList* dl, LockDrawView const& view) {
    float const size = static_cast<float>(kLockCanvas);
    ImVec2 const c{size * 0.5f, size * 0.5f};
    Theme const theme = view.ready ? Chosen() : Omni();
    float const alpha = view.ready ? 1.0f : 0.70f;
    float const closed = size * kLockBox * 0.5f;  // the brackets' half box, closed
    if (view.onActor && view.hidden) {
        // Behind cover: each bracket two short pieces with a gap at the corner, a hollow ring at the chest and an arc over the
        // box (the way round), closing in as the brackets do.
        float const half = closed * (1.0f + 0.5f * (1.0f - Ease(view.lockedFor / 0.18f)));
        float const arm = closed * 0.42f;
        float const gap = arm * 0.30f;
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sy = -1; sy <= 1; sy += 2) {
                float const fx = static_cast<float>(sx);
                float const fy = static_cast<float>(sy);
                ImVec2 const corner{c.x + fx * half, c.y + fy * half};
                std::array<std::array<ImVec2, 2>, 2> const pieces{{{ImVec2{corner.x, corner.y - fy * arm}, ImVec2{corner.x, corner.y - fy * gap}},
                    {ImVec2{corner.x - fx * gap, corner.y}, ImVec2{corner.x - fx * arm, corner.y}}}};
                for (auto const& piece : pieces) {
                    dl->AddLine(piece[0], piece[1], WithAlpha(theme.border, alpha), 6.0f);
                    dl->AddLine(piece[0], piece[1], WithAlpha(theme.borderCore, alpha), 2.0f);
                }
            }
        }
        dl->AddCircle(c, 8.0f, WithAlpha(theme.border, alpha), 24, 4.0f);
        dl->AddCircle(c, 8.0f, WithAlpha(theme.borderCore, alpha), 24, 1.5f);
        // The arch between the top brackets, above the box's edge only.
        ImVec2 const hump{c.x, c.y - half * 0.55f};
        float const humpR = half * 0.62f;
        dl->PathArcTo(hump, humpR, -kPi * 0.74f, -kPi * 0.26f, 24);
        dl->PathStroke(WithAlpha(theme.border, alpha * 0.85f), 0, 5.0f);
        dl->PathArcTo(hump, humpR, -kPi * 0.74f, -kPi * 0.26f, 24);
        dl->PathStroke(WithAlpha(theme.borderCore, alpha), 0, 1.5f);
    } else if (view.onActor) {
        // The brackets close in from half again as wide over 0.18 s.
        float const half = closed * (1.0f + 0.5f * (1.0f - Ease(view.lockedFor / 0.18f)));
        float const arm = closed * 0.42f;
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sy = -1; sy <= 1; sy += 2) {
                float const fx = static_cast<float>(sx);
                float const fy = static_cast<float>(sy);
                ImVec2 const corner{c.x + fx * half, c.y + fy * half};
                std::array<ImVec2, 3> const points{ImVec2{corner.x, corner.y - fy * arm}, corner, ImVec2{corner.x - fx * arm, corner.y}};
                dl->AddPolyline(points.data(), 3, WithAlpha(theme.border, alpha), 0, 6.0f);
                dl->AddPolyline(points.data(), 3, WithAlpha(theme.borderCore, alpha), 0, 2.0f);
            }
        }
        Node(dl, c, 9.0f, WithAlpha(theme.border, alpha));
        Node(dl, c, 4.0f, WithAlpha(theme.borderCore, alpha));
    } else {
        // A place: a slowly turning dashed ring with a cross, smaller.
        float const r = closed * 0.70f;
        DashedCircle(dl, c, r, WithAlpha(theme.border, alpha), 4.0f, 30.0f, 15.0f, view.time * 40.0f);
        float const cross = r * 0.35f;
        dl->AddLine({c.x - cross, c.y}, {c.x + cross, c.y}, WithAlpha(theme.borderCore, alpha), 2.0f);
        dl->AddLine({c.x, c.y - cross}, {c.x, c.y + cross}, WithAlpha(theme.borderCore, alpha), 2.0f);
    }
    // The cooldown ring just outside the box: the run part orange, the rest blue.
    float const ringR = closed * 1.28f;
    float const done = 1.0f - std::clamp(view.cooldown, 0.0f, 1.0f);
    if (done < 1.0f) {
        float const start = -kPi * 0.5f;
        dl->PathArcTo(c, ringR, start, start + 2.0f * kPi, 64);
        dl->PathStroke(WithAlpha(kLine, 0.35f), 0, 2.0f);
        if (done > 0.0f) {
            dl->PathArcTo(c, ringR, start, start + 2.0f * kPi * done, 64);
            dl->PathStroke(WithAlpha(kChevron, 0.95f), 0, 4.0f);
        }
    }
    // The equipped power's icon in a cut-corner box, below and right of the brackets.
    if (view.icon != 0) {
        float const s = size * 0.20f;
        ImVec2 const o{c.x + closed * 1.15f, c.y + closed * 0.75f};
        float const cut = s * 0.25f;
        std::array<ImVec2, 5> const box{ImVec2{o.x, o.y}, ImVec2{o.x + s, o.y}, ImVec2{o.x + s, o.y + s - cut}, ImVec2{o.x + s - cut, o.y + s},
            ImVec2{o.x, o.y + s}};
        dl->AddConvexPolyFilled(box.data(), 5, WithAlpha(theme.fillCentre, alpha));
        dl->AddPolyline(box.data(), 5, WithAlpha(theme.border, alpha), ImDrawFlags_Closed, 2.0f);
        float const pad = s * 0.12f;
        dl->AddImage(ImTextureRef(view.icon), {o.x + pad, o.y + pad}, {o.x + s - pad, o.y + s - pad}, {0.0f, 0.0f}, {1.0f, 1.0f},
            WithAlpha(theme.label, alpha));
    }
    // A cast: a ring growing out of the brackets over 0.35 s.
    if (view.sinceCast >= 0.0f && view.sinceCast < 0.35f) {
        float const t = view.sinceCast / 0.35f;
        float const r = closed * (0.6f + 0.9f * Ease(t));
        dl->AddCircle(c, std::min(r, size * 0.5f - 4.0f), WithAlpha(kBeamCore, 1.0f - t), 64, 6.0f * (1.0f - t) + 1.0f);
    }
}

// ---- Fonts -----------------------------------------------------------------------------------------------------------
namespace {

std::string Utf8(std::wstring const& wide) {
    if (wide.empty()) {
        return {};
    }
    int const n = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(std::max(n, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), n, nullptr, nullptr);
    return out;
}

ImFont* FirstFont(ImGuiIO& io, std::vector<std::filesystem::path> const& paths, std::string& name) {
    for (std::filesystem::path const& path : paths) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            if (ImFont* font = io.Fonts->AddFontFromFileTTF(Utf8(path.wstring()).c_str(), 48.0f)) {
                name = Utf8(path.filename().wstring());
                return font;
            }
        }
    }
    return nullptr;
}

}  // namespace

Fonts LoadFonts(ImGuiIO& io, std::vector<std::filesystem::path> const& folders, std::string& chosen) {
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows, MAX_PATH);
    std::filesystem::path const system = std::filesystem::path(windows) / L"Fonts";
    std::vector<std::filesystem::path> labels;
    std::vector<std::filesystem::path> titles;
    std::vector<std::filesystem::path> bodies;
    for (std::filesystem::path const& folder : folders) {
        labels.push_back(folder / L"Rajdhani-Bold.ttf");
        titles.push_back(folder / L"TitilliumWeb-SemiBold.ttf");
        bodies.push_back(folder / L"TitilliumWeb-Regular.ttf");
    }
    for (auto* list : {&labels, &titles, &bodies}) {
        list->push_back(system / L"bahnschrift.ttf");
        list->push_back(system / L"segoeui.ttf");
    }
    Fonts fonts;
    std::string labelName;
    // The game's own Biomass (the user, 2026-11-05: "use the games own font"), built from the player's own game-art cache
    // (game/GameArt copies GUI_SF_Fonts there) through core/gfx; kept alive for the atlas. Missing: the fonts below.
    {
        static std::vector<std::uint8_t> biomass;
        if (biomass.empty()) {
            wchar_t local[MAX_PATH]{};
            if (GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH) != 0) {
                std::filesystem::path const file = std::filesystem::path(local) / L"MEVR" / L"gameart" / L"GUI_SF_Fonts.Fonts.gfx";
                std::ifstream in(file, std::ios::binary);
                std::vector<std::uint8_t> const bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (!bytes.empty()) {
                    if (auto const movie = gfx::Movie::Parse(bytes)) {
                        for (gfx::FontInfo const& info : gfx::Fonts(*movie)) {
                            if (info.name.starts_with("Biomass")) {
                                if (auto ttf = gfx::FontAsTtf(*movie, info.id, "ME1 Biomass")) {
                                    biomass = std::move(*ttf);
                                }
                                break;
                            }
                        }
                    }
                }
            }
        }
        if (!biomass.empty()) {
            ImFontConfig config;
            config.FontDataOwnedByAtlas = false;
            fonts.label = io.Fonts->AddFontFromMemoryTTF(biomass.data(), static_cast<int>(biomass.size()), 48.0f, &config);
            if (fonts.label != nullptr) {
                fonts.gameFont = true;
                labelName = "the game's Biomass";
            }
        }
    }
    std::string titleName;
    std::string bodyName;
    if (fonts.label == nullptr) {
        fonts.label = FirstFont(io, labels, labelName);
    }
    fonts.title = FirstFont(io, titles, titleName);
    fonts.body = FirstFont(io, bodies, bodyName);
    if (fonts.label == nullptr) {
        fonts.label = io.Fonts->AddFontDefault();
        labelName = "ImGui's default";
    }
    if (fonts.title == nullptr) {
        fonts.title = fonts.label;
        titleName = labelName;
    }
    if (fonts.body == nullptr) {
        fonts.body = fonts.title;
        bodyName = titleName;
    }
    chosen = "labels " + labelName + ", title " + titleName + ", text " + bodyName;
    return fonts;
}

}  // namespace mevr::host::power_wheel_draw
