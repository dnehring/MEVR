// SPDX-License-Identifier: MIT
#include "game/SkycarRestyle.hpp"

#if defined(MEVR_GAME_LE2)
#include "core/Log.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <vector>

namespace mevr::game::skycar_restyle {
namespace {

#include "game/SkycarRestyleTable.inc"

constexpr std::uint32_t kCount = static_cast<std::uint32_t>(std::size(kRestyleTriangles));
constexpr std::uint32_t kIndexTriangles = 9946;  // the hide table's mesh (kRestyleIndexHash)
constexpr std::uint32_t kIndexBytes = kIndexTriangles * 3 * 2;
constexpr std::uint32_t kVertexBytes = kSkinVertexCount * kSkinVertexStride;
constexpr std::uint32_t kPositionAt = 16;  // a skinned vertex: TangentX, TangentZ, bones, weights, then the position's floats
constexpr std::uint32_t kStaticStride = 12;  // our parts: positions (3 floats); tangents (TangentX, TangentZ, half UV)
constexpr std::array<std::uint8_t, 8> kTangentMarks{0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};  // Restyle.cs
constexpr float kOffset[3] = {-6.448f, -26.049f, 62.744f};  // a stock vertex in the taxi frame: (-x, -y, z) + this (research/130 5a)

// Placeholder triangle k's point (Restyle.cs Placeholder: integers, so both write the same bytes).
std::array<float, 3> Placeholder(std::uint32_t k) {
    if (k == 0) return {90.0f, -35.0f, 88.0f};
    if (k == 1) return {350.0f, 20.0f, 142.0f};
    return {static_cast<float>(100 + k % 128), static_cast<float>(-20 + static_cast<int>(k % 16)), static_cast<float>(95 + k % 32)};
}

struct State {
    VertexCopier copier = nullptr;
    FillArmer armer = nullptr;
    FillCounter counter = nullptr;
    bool watching = false;
    int positions = 0, tangents = 0;  // the fills' ids
    std::string why = "waiting for the host (HostServices v54)";
} g;

void Note(std::string text, bool warn) {
    if (text == g.why) return;
    g.why = std::move(text);
    if (warn) log::Warn("LE2 Skycar restyle: {}", g.why);
    else log::Info("LE2 Skycar restyle: {}", g.why);
}

struct V3 {
    float x = 0, y = 0, z = 0;
};
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 Unit(V3 a) {
    float const l = std::sqrt(Dot(a, a));
    return l > 1e-12f ? a * (1.0f / l) : V3{};
}
// A packed normal's first three bytes (b / 127.5 - 1) and back.
V3 Unpack(std::uint8_t const* b) { return {b[0] / 127.5f - 1.0f, b[1] / 127.5f - 1.0f, b[2] / 127.5f - 1.0f}; }
void Pack(V3 n, std::uint8_t* b) {
    float const c[3] = {n.x, n.y, n.z};
    for (int i = 0; i < 3; ++i) b[i] = static_cast<std::uint8_t>(std::clamp(std::lround(c[i] * 127.5f + 127.5f), 0L, 255L));
}

// The car's bytes are in: the fills worked out and armed.
void Arm(std::vector<std::uint8_t> const& vertices, std::vector<std::uint8_t> const& indices) {
    std::vector<std::uint8_t> matchPos(std::size_t{kCount} * 3 * kStaticStride), fillPos(matchPos.size());
    std::vector<std::uint8_t> matchTan(std::size_t{kCount} * 3 * 8), fillTan(matchTan.size());
    std::vector<V3> pos(std::size_t{kCount} * 3);
    for (std::uint32_t k = 0; k < kCount; ++k) {
        std::uint32_t const t = kRestyleTriangles[k];
        if (t >= kIndexTriangles) {
            Note(std::format("not armed: triangle {} is past the car's {}", t, kIndexTriangles), true);
            return;
        }
        auto const point = Placeholder(k);
        for (std::uint32_t c = 0; c < 3; ++c) {
            std::uint16_t v = 0;
            std::memcpy(&v, indices.data() + (std::size_t{t} * 3 + c) * 2, 2);
            if (v >= kSkinVertexCount) {
                Note(std::format("not armed: triangle {} names vertex {} of {}", t, v, kSkinVertexCount), true);
                return;
            }
            std::uint8_t const* const rec = vertices.data() + std::size_t{v} * kSkinVertexStride;
            float p[3];
            std::memcpy(p, rec + kPositionAt, sizeof p);
            float const taxi[3] = {-p[0] + kOffset[0], -p[1] + kOffset[1], p[2] + kOffset[2]};
            std::size_t const r = std::size_t{k} * 3 + c;
            pos[r] = {taxi[0], taxi[1], taxi[2]};
            std::memcpy(matchPos.data() + r * kStaticStride, point.data(), kStaticStride);
            std::memcpy(fillPos.data() + r * kStaticStride, taxi, kStaticStride);
            // The tangents turned half a circle about z, as the position: x and y negated (a packed byte b is b/127.5 - 1).
            std::uint8_t tangent[8];
            std::memcpy(tangent, rec, 8);
            for (int n : {0, 1, 4, 5}) tangent[n] = static_cast<std::uint8_t>(255 - tangent[n]);
            std::memcpy(matchTan.data() + r * 8, kTangentMarks.data(), 8);
            std::memcpy(fillTan.data() + r * 8, tangent, 8);
        }
    }
    // Smooth normals over the faces (research/130 5g): the car's normals are split at hard edges its gloss hid, and in our matte
    // material each split shows as a lit facet. A corner's normal is the area-weighted sum of the faces meeting at its point
    // within kCrease of its own face, each face turned to the side the car's own normals give it.
    constexpr float kCrease = 0.5f;  // cos 60 degrees
    std::vector<V3> face(kCount), areaNormal(kCount);
    for (std::uint32_t k = 0; k < kCount; ++k) {
        V3 const n = Cross(pos[k * 3 + 1] - pos[k * 3], pos[k * 3 + 2] - pos[k * 3]);  // length: twice the area
        V3 game{};
        for (std::uint32_t c = 0; c < 3; ++c) game = game + Unpack(fillTan.data() + (std::size_t{k} * 3 + c) * 8 + 4);
        areaNormal[k] = Dot(n, game) < 0 ? n * -1.0f : n;
        face[k] = Unit(areaNormal[k]);
    }
    unsigned smoothed = 0;
    for (std::uint32_t k = 0; k < kCount; ++k) {
        for (std::uint32_t c = 0; c < 3; ++c) {
            V3 const at = pos[k * 3 + c];
            V3 sum{};
            for (std::uint32_t j = 0; j < kCount; ++j) {
                if (Dot(face[j], face[k]) < kCrease) continue;
                for (std::uint32_t d = 0; d < 3; ++d) {
                    V3 const e = pos[j * 3 + d] - at;
                    if (Dot(e, e) < 0.01f) {
                        sum = sum + areaNormal[j];
                        break;
                    }
                }
            }
            V3 const n = Unit(sum);
            if (Dot(n, n) < 0.5f) continue;
            std::uint8_t* const tangent = fillTan.data() + (std::size_t{k} * 3 + c) * 8;
            V3 const x = Unpack(tangent);
            V3 const along = Unit(x - n * Dot(x, n));
            if (Dot(along, along) > 0.5f) Pack(along, tangent);
            Pack(n, tangent + 4);  // the fourth bytes (the binormal's sign) kept
            ++smoothed;
        }
    }
    log::Info("LE2 Skycar restyle: {} of {} corners smoothed over the faces", smoothed, kCount * 3);
    g.positions = g.armer(kStaticStride, kStaticStride, kCount * 3, matchPos.data(), fillPos.data());
    g.tangents = g.armer(kStaticStride, 8, kCount * 3, matchTan.data(), fillTan.data());
    if (g.positions == 0 || g.tangents == 0) {
        Note(std::format("the host refused a fill (positions {}, tangents {})", g.positions, g.tangents), true);
        return;
    }
    Note(std::format("armed: {} of the car's triangles for our section (fills {} and {})", kCount, g.positions, g.tangents), false);
}

} // namespace

void SetHost(VertexCopier copier, FillArmer armer, FillCounter counter) {
    g.copier = copier;
    g.armer = armer;
    g.counter = counter;
    if (copier == nullptr || armer == nullptr || counter == nullptr || g.positions != 0) return;
    // The watch runs before the chase loads. Allocate the scratch space just once.
    static std::vector<std::uint8_t> vertices(kVertexBytes);
    bool const haveVertices = copier(kVertexBytes, kSkinVertexHash, vertices.data());  // the first call starts the watch
    if (!g.watching) {
        g.watching = true;
        Note(std::format("watching for the car's vertex buffer ({} bytes, hash 0x{:016X})", kVertexBytes, kSkinVertexHash), false);
    }
    if (!haveVertices) return;
    static std::vector<std::uint8_t> indices(kIndexBytes);
    if (!copier(kIndexBytes, kRestyleIndexHash, indices.data())) {
        Note("the car's vertex buffer met, its index buffer not yet", false);
        return;
    }
    Arm(vertices, indices);
}

bool Filled() {
    return g.counter != nullptr && g.positions != 0 && g.tangents != 0 && g.counter(g.positions) > 0 && g.counter(g.tangents) > 0;
}

std::span<std::uint32_t const> Triangles() { return kRestyleTriangles; }

std::string Status() {
    unsigned const p = g.counter != nullptr && g.positions != 0 ? g.counter(g.positions) : 0;
    unsigned const t = g.counter != nullptr && g.tangents != 0 ? g.counter(g.tangents) : 0;
    return std::format("restyle: {} triangles, fills positions {} tangents {}; {}", kCount, p, t, g.why);
}

} // namespace mevr::game::skycar_restyle
#endif
