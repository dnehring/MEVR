// SPDX-License-Identifier: MIT
// Offline tests for one Draw's blind wedge (core/vr/OtherEyeWedge, research/37 "The other eye's wedge"): an occlusion
// box only the replayed eye sees is answered visible.
//
// The eyes are a Quest 3's as the fake-headset recordings carry them (gotchas/cpu-window-off-the-eyes-frustum): the left
// eye 54 degrees left, 40 right, 44 up, 55 down; the right eye its mirror image; 6.4 cm apart. The rendered eye is the
// left (one Draw's pass 0), so the right eye's outer wedge runs from 40 to 54 degrees right.

#include "core/vr/OtherEyeWedge.hpp"

#include <cmath>
#include <cstdio>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/OtherEyeWedgeTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace ow = mevr::vr::other_eye_wedge;

constexpr float kDeg = 0.0174532925f;

ow::Frustum Eye(float leftDeg, float rightDeg, float upDeg, float downDeg) {
    return {std::tan(leftDeg * kDeg), std::tan(rightDeg * kDeg), std::tan(upDeg * kDeg), std::tan(downDeg * kDeg)};
}

// UE3's off-centre perspective for row vectors (x right, y up, z forward in view space; w = z; reversed depth with a
// near plane at 0.1).
void Projection(ow::Frustum const& f, float m[16]) {
    for (int i = 0; i < 16; ++i) {
        m[i] = 0.0f;
    }
    m[0] = 2.0f / (f.tanR - f.tanL);
    m[8] = -(f.tanR + f.tanL) / (f.tanR - f.tanL);
    m[5] = 2.0f / (f.tanU - f.tanD);
    m[9] = -(f.tanU + f.tanD) / (f.tanU - f.tanD);
    m[11] = 1.0f;
    m[14] = 0.1f;
}

// The 8 corners of a box centred at c with half extent e, x y z per point (stride 3), shifted by `shift`.
void Box(float cx, float cy, float cz, float e, float out[24], float sx = 0.0f, float sy = 0.0f, float sz = 0.0f) {
    int k = 0;
    for (int i = 0; i < 8; ++i) {
        out[k++] = cx + ((i & 1) ? e : -e) + sx;
        out[k++] = cy + ((i & 2) ? e : -e) + sy;
        out[k++] = cz + ((i & 4) ? e : -e) + sz;
    }
}

// A box in the direction `yawDeg` right and `pitchDeg` up from the left eye, `dist` metres away.
void BoxAt(float yawDeg, float pitchDeg, float dist, float e, float out[24]) {
    Box(dist * std::tan(yawDeg * kDeg), dist * std::tan(pitchDeg * kDeg), dist, e, out);
}

}  // namespace

int RunOtherEyeWedgeTests() {
    gFailures = 0;
    ow::Frustum const left = Eye(-54.0f, 40.0f, 44.0f, -55.0f);
    ow::Frustum const right = Eye(-40.0f, 54.0f, 44.0f, -55.0f);
    float m[16];
    Projection(left, m);
    float const ipd = 0.064f;
    ow::Range const other = ow::OtherInSelf(left, right, ipd, 0.0f);

    // The right eye's right edge lies past the left eye's NDC +1; its left edge inside it.
    CHECK(other.xMax > 1.2f && other.xMin > -1.0f);
    CHECK(std::fabs(other.yMin + 1.0f) < 1e-4f && std::fabs(other.yMax - 1.0f) < 1e-4f);
    // The same eye twice: the range is the eye's own NDC, widened by the margin.
    ow::Range const same = ow::OtherInSelf(left, left, 0.0f, 0.02f);
    CHECK(std::fabs(same.xMin + 1.02f) < 1e-4f && std::fabs(same.xMax - 1.02f) < 1e-4f);
    // An unusable frustum: the whole NDC, no offset.
    ow::Range const none = ow::OtherInSelf({0, 0, 0, 0}, right, ipd, 0.0f);
    CHECK(none.xMin == -1.0f && none.xMax == 1.0f && none.offsetX == 0.0f);

    float box[24];
    // Straight ahead, 5 m: the left eye sees it.
    BoxAt(0.0f, 0.0f, 5.0f, 0.2f, box);
    CHECK(ow::Classify(box, 8, 3, m, other) == ow::Verdict::InSelf);
    // 47 degrees right, 5 m: inside the right eye's wedge only.
    BoxAt(47.0f, 0.0f, 5.0f, 0.2f, box);
    CHECK(ow::Classify(box, 8, 3, m, other) == ow::Verdict::OnlyOther);
    // 47 degrees left: inside the left eye (its own outer wedge).
    BoxAt(-47.0f, 0.0f, 5.0f, 0.2f, box);
    CHECK(ow::Classify(box, 8, 3, m, other) == ow::Verdict::InSelf);
    // 65 degrees right: beyond both eyes.
    BoxAt(65.0f, 0.0f, 5.0f, 0.2f, box);
    CHECK(ow::Classify(box, 8, 3, m, other) == ow::Verdict::Neither);
    // 47 degrees right but 60 degrees up: above both eyes, never answered visible.
    BoxAt(47.0f, 60.0f, 5.0f, 0.2f, box);
    CHECK(ow::Classify(box, 8, 3, m, other) == ow::Verdict::Neither);
    // Astride the left eye's right edge (40 degrees): partly inside, the GPU measures it.
    BoxAt(40.0f, 0.0f, 5.0f, 0.3f, box);
    CHECK(ow::Classify(box, 8, 3, m, other) == ow::Verdict::InSelf);
    // Behind the eye: left to the engine.
    Box(0.0f, 0.0f, -2.0f, 0.2f, box);
    CHECK(ow::Classify(box, 8, 3, m, other) == ow::Verdict::Straddles);
    // A corner through the eye plane: the same.
    Box(5.0f, 0.0f, 0.0f, 0.3f, box);
    CHECK(ow::Classify(box, 8, 3, m, other) == ow::Verdict::Straddles);

    // Close by, the eyes' 6.4 cm matter: 57 degrees right of the left eye at 0.3 m is 53 degrees right of the right eye.
    BoxAt(57.0f, 0.0f, 0.3f, 0.005f, box);
    CHECK(ow::Classify(box, 8, 3, m, other) == ow::Verdict::OnlyOther);
    ow::Range const noOffset = ow::OtherInSelf(left, right, 0.0f, 0.0f);
    CHECK(ow::Classify(box, 8, 3, m, noOffset) == ow::Verdict::Neither);

    // The same boxes in translated coordinates: M = T(-c) x P, the corners moved by c. The verdicts don't change.
    {
        float const c[3] = {1234.0f, -567.0f, 89.0f};
        float mt[16];
        for (int i = 0; i < 16; ++i) {
            mt[i] = m[i];
        }
        for (int col = 0; col < 4; ++col) {
            mt[12 + col] = m[12 + col] - (c[0] * m[col] + c[1] * m[4 + col] + c[2] * m[8 + col]);
        }
        float moved[24];
        Box(5.0f * std::tan(47.0f * kDeg), 0.0f, 5.0f, 0.2f, moved, c[0], c[1], c[2]);
        CHECK(ow::Classify(moved, 8, 3, mt, other) == ow::Verdict::OnlyOther);
        Box(0.0f, 0.0f, 5.0f, 0.2f, moved, c[0], c[1], c[2]);
        CHECK(ow::Classify(moved, 8, 3, mt, other) == ow::Verdict::InSelf);
    }

    // A query's draw: the engine's batches are boxes of 8; one wedge box among them is enough.
    {
        float batch[48];
        BoxAt(0.0f, 0.0f, 5.0f, 0.2f, batch);
        BoxAt(47.0f, 0.0f, 5.0f, 0.2f, batch + 24);
        int groups = 0;
        CHECK(ow::AnyOnlyOther(batch, 16, 3, m, other, &groups) && groups == 2);
        BoxAt(10.0f, 0.0f, 5.0f, 0.2f, batch + 24);
        CHECK(!ow::AnyOnlyOther(batch, 16, 3, m, other, &groups) && groups == 2);
        // A stride wider than the position (12-byte positions in a 16-byte vertex).
        float wide[32];
        BoxAt(47.0f, 0.0f, 5.0f, 0.2f, box);
        for (int i = 0; i < 8; ++i) {
            wide[i * 4] = box[i * 3];
            wide[i * 4 + 1] = box[i * 3 + 1];
            wide[i * 4 + 2] = box[i * 3 + 2];
            wide[i * 4 + 3] = 99.0f;
        }
        CHECK(ow::AnyOnlyOther(wide, 8, 4, m, other, &groups) && groups == 1);
        // Not a multiple of 8: one convex group (Umbra's test geometry).
        CHECK(ow::AnyOnlyOther(box, 6, 3, m, other, &groups) && groups == 1);
        CHECK(!ow::AnyOnlyOther(nullptr, 0, 3, m, other, &groups) && groups == 0);
    }
    return gFailures;
}
