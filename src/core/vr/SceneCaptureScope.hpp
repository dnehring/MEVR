// SPDX-License-Identifier: MIT
#pragma once

// A scene capture renders INSIDE the eye's render command (research/47 "Why a capture took an eye"): the capture loop
// runs at the top of 0x76EE20, before that eye's own passes. So the per-render state the eye's hooks keep is the wrong
// state for a capture's passes: the rules for it, free of the engine so the tests can read them (plugin/RenderLevers
// holds the thread-local state and the hooks).

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace mevr::vr::scene_capture {

// What the eye's scene-render hook arranged for the render it is inside.
struct EyeRenderState {
    int renderIndex = -1;         // the render's place in the frame; -1 = no eye (every eye check false)
    bool skipPasses = false;      // sharePass 3: the pass functions return at once
    bool oneDrawFinish = false;   // sharePass 5: this render's finish ends the recording and replays the second eye
    bool oneDrawCheck = false;    // sharePass 5 in the fallback: this render's finish checks the pass-1 record
};

// The state a capture's passes run under: no eye index, the passes run, and no finish of the capture's may be taken for
// the eye's. The caller puts the returned-from state back when the capture is done.
constexpr EyeRenderState DuringCapture(EyeRenderState) {
    return EyeRenderState{};
}

// The final post-process pass asks the scene targets for the backbuffer. The eye's render gets the backbuffer. A
// capture's gets its own target (the view family's), when that is known and has a size: its quad covers the family's
// target in clip space, so on the backbuffer it would fill the whole eye.
enum class FinalTarget { Backbuffer, CaptureTarget };
constexpr FinalTarget ChooseFinalTarget(int captureDepth, bool haveRenderer, std::uint32_t sizeX, std::uint32_t sizeY) {
    return captureDepth > 0 && haveRenderer && sizeX != 0 && sizeY != 0 ? FinalTarget::CaptureTarget : FinalTarget::Backbuffer;
}

// The eye's draw counter runs through the captures inside it; what the recorder should have seen is the difference.
constexpr std::uint32_t EyeDrawsIssued(std::uint32_t after, std::uint32_t before, std::uint32_t inCaptures) {
    std::uint32_t const issued = after - before;
    return inCaptures < issued ? issued - inCaptures : 0;
}

// A planar reflection capture blanked by [Performance] planarReflections = 0 (game/CaptureHold -> host v57).
// MaxViewDistanceOverride = 1 cm alone leaves dynamic skeletal-mesh pawns and translucent holograms rendering into the
// reflection target; the host skips the capture's Umbra query and scene render after clearing its D3D11 target to black.
struct BlankedTarget {
    std::uint64_t target = 0;    // UTextureRenderTarget2D* (matches FSceneCaptureProbe + 0x1C on LE1)
    std::uint64_t resource = 0;  // FTextureRenderTarget2DResource* (Engine.Texture.Resource)
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    float alpha = 1.0f;          // kept from TextureRenderTarget2D.ClearColor[3]
};

// Whether a depth texture clear belongs to the eye's scene pass. Exact match always qualifies. When a wider SceneCapture2D
// (e.g. a 2118x1192 spectator camera with a 1792x1920 eye backbuffer) widens UE3's shared FSceneRenderTargets buffer to
// max(eyeW, captureW) x max(eyeH, captureH), the eye still renders with a viewport matching eyeW x eyeH; checking that
// viewport accepts the pooled eye depth clear while still rejecting shadow maps and the SceneCapture2D's own clears.
constexpr bool SceneDepthMatchesEye(std::uint32_t texW, std::uint32_t texH, std::uint32_t samples,
    std::uint32_t eyeW, std::uint32_t eyeH, bool haveViewport, std::uint32_t vpW, std::uint32_t vpH,
    bool requireSingleSample = true) {
    if (eyeW == 0 || eyeH == 0) return false;
    if (requireSingleSample && samples != 1) return false;
    if (texW == eyeW && texH == eyeH) return true;
    return texW >= eyeW && texH >= eyeH && haveViewport && vpW == eyeW && vpH == eyeH;
}

// One pass-0 FSceneView camera built on the game thread, paired with the exact pose arm it latched.
// UE3 allows the game thread to run one frame ahead of the render thread, so reading a single live pair-arm atomic on
// the render thread at CaptureStereoPass(0) races whenever the game thread starts frame N+1 before frame N finishes
// rendering (tagging frame N's pixels with frame N+1's pose -> 1-frame head-turn jitter). Matching the render thread's
// FSceneRenderer ViewMatrix + PreViewTranslation against this ring resolves the exact arm that built those pixels.
struct DrawnCameraRecord {
    std::uint64_t seq = 0;  // strictly increasing game-thread Draw sequence (0 = empty)
    std::uint64_t arm = 0;  // latched head pose arm
    float rot[9]{};         // world->view 3x3 (rot[3*i+j] = VM[4*j+i])
    float pos[3]{};         // -PreViewTranslation (UU)
};

inline std::uint64_t MatchDrawnCameraArm(DrawnCameraRecord const* records, std::size_t count, float const rot[9],
    float const pos[3], std::uint64_t lastConsumedSeq, std::uint64_t* matchedSeqOut = nullptr) {
    if (records == nullptr || count == 0 || rot == nullptr || pos == nullptr) {
        return 0;
    }
    auto errorsOf = [&](DrawnCameraRecord const& r, float& rotErr, float& posErr) {
        rotErr = 0.0f;
        for (int i = 0; i < 9; ++i) {
            float const d = std::fabs(r.rot[i] - rot[i]);
            if (d > rotErr) rotErr = d;
        }
        posErr = 0.0f;
        for (int i = 0; i < 3; ++i) {
            float const d = std::fabs(r.pos[i] - pos[i]);
            if (d > posErr) posErr = d;
        }
    };
    // Pass 1: exact unconsumed match (bit-identical or within tiny float noise). On a still head where multiple
    // unconsumed frames share the same camera, prefer the oldest seq > lastConsumedSeq to preserve strict FIFO order.
    constexpr float kExactRot = 1e-4f;
    constexpr float kExactPos = 0.05f;
    bool haveExact = false;
    std::size_t exactIdx = 0;
    float exactRot = 0.0f;
    float exactPos = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        DrawnCameraRecord const& r = records[i];
        if (r.seq <= lastConsumedSeq || r.arm == 0) continue;
        float rErr = 0.0f, pErr = 0.0f;
        errorsOf(r, rErr, pErr);
        if (rErr > kExactRot || pErr > kExactPos) continue;
        if (!haveExact) {
            haveExact = true;
            exactIdx = i;
            exactRot = rErr;
            exactPos = pErr;
            continue;
        }
        // Treat entries that are both near-identical to the query as a tie and break ties by oldest seq (FIFO).
        bool const tied = std::fabs(rErr - exactRot) <= 1e-6f && std::fabs(pErr - exactPos) <= 1e-3f;
        if (tied ? (r.seq < records[exactIdx].seq)
                 : (rErr * 100.0f + pErr < exactRot * 100.0f + exactPos)) {
            exactIdx = i;
            exactRot = rErr;
            exactPos = pErr;
        }
    }
    if (haveExact) {
        if (matchedSeqOut != nullptr) *matchedSeqOut = records[exactIdx].seq;
        return records[exactIdx].arm;
    }
    // Pass 2: loose fallback across all valid records (tolerates minor drift or a re-rendered frame), preferring
    // unconsumed records when scores are close.
    constexpr float kLooseRot = 5e-3f;
    constexpr float kLoosePos = 2.0f;
    bool haveLoose = false;
    std::size_t looseIdx = 0;
    float looseScore = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        DrawnCameraRecord const& r = records[i];
        if (r.seq == 0 || r.arm == 0) continue;
        float rErr = 0.0f, pErr = 0.0f;
        errorsOf(r, rErr, pErr);
        if (rErr > kLooseRot || pErr > kLoosePos) continue;
        float const score = rErr * 100.0f + pErr * 0.01f;
        if (!haveLoose) {
            haveLoose = true;
            looseIdx = i;
            looseScore = score;
            continue;
        }
        bool const curUnconsumed = r.seq > lastConsumedSeq;
        bool const bestUnconsumed = records[looseIdx].seq > lastConsumedSeq;
        if (std::fabs(score - looseScore) <= 1e-4f) {
            if (curUnconsumed != bestUnconsumed ? curUnconsumed
                : (curUnconsumed ? r.seq < records[looseIdx].seq : r.seq > records[looseIdx].seq)) {
                looseIdx = i;
                looseScore = score;
            }
        } else if (score < looseScore) {
            looseIdx = i;
            looseScore = score;
        }
    }
    if (haveLoose) {
        if (matchedSeqOut != nullptr) *matchedSeqOut = records[looseIdx].seq;
        return records[looseIdx].arm;
    }
    return 0;
}

}  // namespace mevr::vr::scene_capture
