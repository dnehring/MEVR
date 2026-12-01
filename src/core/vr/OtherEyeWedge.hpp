// SPDX-License-Identifier: MIT
#pragma once

// One Draw a frame's blind wedge (research/37 "The other eye's wedge", [Performance] otherEyeWedge).
//
// With one engine render a frame (sharePass = 5) and each eye on its own frustum (oneDrawWindow = 0), the frame's only
// render is the first eye's, and its occlusion tests decide what the replayed second eye draws too. Those tests draw
// bounding boxes through the first eye's matrix against its depth buffer: a box wholly outside the first eye's frustum
// rasterises no pixel and its primitive reads "occluded", though the second eye's outer wedge shows it (on a Quest 3 the
// right eye's outer 14 degrees, the outer quarter of its image). Turning the head that way brings new things in exactly
// there, so they appear late at the image's edge (players' reports, 2026-12-01; research/37 experiment 10).
//
// The rule: a query box wholly outside the rendered eye's frustum but not outside the other eye's is answered "visible".
// The GPU can't measure it, and the conservative answer only ever draws more.
//
// Coordinates: the box corners as the engine wrote them for the GPU, M the matrix the GPU draws them with (row vectors:
// clip = [x y z 1] x M, D3D clip space, w the view depth), so the test is the rasteriser's own. The other eye's frustum
// is given in the rendered eye's NDC from the two eyes' tangents (both look the same way; their 6.5 cm apart is the
// other eye's offset along the view's x).

namespace mevr::vr::other_eye_wedge {

struct Frustum {
    float tanL, tanR, tanU, tanD;  // signed: left and down negative
};

// The other eye's frustum as seen in the rendered eye's clip space: x' = x - selfP0 * offsetX, then its NDC ranges.
struct Range {
    float xMin = -1.0f, xMax = 1.0f, yMin = -1.0f, yMax = 1.0f;
    float selfP0 = 1.0f;    // the rendered eye's x scale: 2 / (tanR - tanL)
    float offsetX = 0.0f;   // the other eye's position along the rendered eye's view x, in the matrix's units
};

constexpr bool Usable(Frustum const& f) {
    return f.tanR - f.tanL > 0.01f && f.tanU - f.tanD > 0.01f;
}

// The other eye's NDC ranges in the rendered eye's projection (UE3's off-centre terms: ndc = p0 tan + p8, p8 =
// -(r + l) / (r - l); y alike with up positive), widened by `margin` NDC each way.
constexpr Range OtherInSelf(Frustum const& self, Frustum const& other, float offsetX, float margin) {
    Range r;
    if (!Usable(self) || !Usable(other)) {
        return r;
    }
    float const p0 = 2.0f / (self.tanR - self.tanL), p8 = -(self.tanR + self.tanL) / (self.tanR - self.tanL);
    float const p5 = 2.0f / (self.tanU - self.tanD), p9 = -(self.tanU + self.tanD) / (self.tanU - self.tanD);
    r.xMin = p0 * other.tanL + p8 - margin;
    r.xMax = p0 * other.tanR + p8 + margin;
    r.yMin = p5 * other.tanD + p9 - margin;
    r.yMax = p5 * other.tanU + p9 + margin;
    r.selfP0 = p0;
    r.offsetX = offsetX;
    return r;
}

enum class Verdict {
    InSelf,     // the rendered eye's frustum may hold it: the GPU's answer stands
    OnlyOther,  // outside the rendered eye's frustum, inside the other eye's: answer "visible"
    Neither,    // outside both
    Straddles,  // a corner at or behind the eye: the GPU's answer stands (the engine treats near boxes itself)
};

// One convex group of points (`count` points, `strideFloats` apart, x y z first) drawn through M.
inline Verdict Classify(float const* points, int count, int strideFloats, float const m[16], Range const& other) {
    if (points == nullptr || count <= 0 || strideFloats < 3) {
        return Verdict::InSelf;
    }
    // Every corner beyond the same plane: the group is beyond it.
    bool selfRight = true, selfLeft = true, selfUp = true, selfDown = true;
    bool otherRight = true, otherLeft = true, otherUp = true, otherDown = true;
    for (int i = 0; i < count; ++i) {
        float const* p = points + static_cast<long long>(i) * strideFloats;
        float const x = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12];
        float const y = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13];
        float const w = p[0] * m[3] + p[1] * m[7] + p[2] * m[11] + m[15];
        if (!(w > 1e-3f)) {
            return Verdict::Straddles;
        }
        selfRight = selfRight && x > w;
        selfLeft = selfLeft && x < -w;
        selfUp = selfUp && y > w;
        selfDown = selfDown && y < -w;
        float const xo = x - other.selfP0 * other.offsetX;
        otherRight = otherRight && xo > other.xMax * w;
        otherLeft = otherLeft && xo < other.xMin * w;
        otherUp = otherUp && y > other.yMax * w;
        otherDown = otherDown && y < other.yMin * w;
    }
    if (!(selfRight || selfLeft || selfUp || selfDown)) {
        return Verdict::InSelf;
    }
    if (otherRight || otherLeft || otherUp || otherDown) {
        return Verdict::Neither;
    }
    return Verdict::OnlyOther;
}

// A query's whole draw: the engine's batches are boxes of 8 corners each (UE3's FOcclusionQueryBatcher: one or many
// primitives per query); anything else (Umbra's test geometry) is one convex group. True when any group is OnlyOther;
// `groups` counts the groups tested.
inline bool AnyOnlyOther(float const* points, int count, int strideFloats, float const m[16], Range const& other, int* groups) {
    int tested = 0;
    bool any = false;
    if (count > 0 && count % 8 == 0) {
        for (int g = 0; g < count / 8 && !any; ++g) {
            ++tested;
            any = Classify(points + static_cast<long long>(g) * 8 * strideFloats, 8, strideFloats, m, other) == Verdict::OnlyOther;
        }
    } else if (count > 0) {
        tested = 1;
        any = Classify(points, count, strideFloats, m, other) == Verdict::OnlyOther;
    }
    if (groups != nullptr) {
        *groups = tested;
    }
    return any;
}

}  // namespace mevr::vr::other_eye_wedge
