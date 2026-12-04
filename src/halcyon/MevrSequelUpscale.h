// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "MevrMetricView.h"
#include "MevrSeams.h"

namespace MevrSequelUpscale {

inline void SetGuideWorld(MevrMetricView::Plan& plan, int gameMode,
                          bool (*readWorld)(std::uint64_t*, bool*) noexcept)
{
    if (plan.mode != 2 || gameMode != 0 || !MevrSeams::TemporalGuidesWanted()) return;
    bool pawn = false;
    std::uint64_t world = 0;
    if (readWorld(&world, &pawn) && pawn && world) {
        plan.guideWorld = world;
        MevrSeams::TemporalRasterOffset(plan.jitterNdc.data());
    }
}

#if defined(MEVR_STEREO_NGX)
inline void Prewarm(ID3D11DeviceContext* ctx, void* session, ID3D11Texture2D* backbuffer, unsigned width, unsigned height,
                    unsigned recommendedWidth, unsigned recommendedHeight)
{
    if (!MevrSeams::StereoDlssNeedsPrewarm()) return;
    MevrSeams::EyeImageSize(width, height, recommendedWidth, recommendedHeight, &width, &height);
    MevrSeams::StereoDlssPrewarm(ctx, session, backbuffer, width, height);
}

// Called once before either eye is acquired. The caller retains the native
// textures for depth submission and cinema. Both replacements succeed together.
inline void PrepareEyeCopies(ID3D11DeviceContext* ctx, void* session, std::uint64_t world, std::uint64_t sequence,
                             int pass0Eye, unsigned width, unsigned height, ID3D11Texture2D* (&sources)[2])
{
    MevrSeams::StereoDlssTiming(ctx, 0);
    if (!world || !MevrSeams::StereoDlssWanted()) return;
    MevrSeams::DepthLayerFrame frame;
    frame.session = session;
    frame.context = ctx;
    frame.worldIdentity = world;
    frame.captureSequence = sequence;
    frame.pass0Eye = pass0Eye;
    for (int pass = 0; pass < 2; ++pass) {
        frame.colour[pass] = sources[pass];
        frame.eyeWidth[pass] = width;
        frame.eyeHeight[pass] = height;
    }
    ID3D11Texture2D* outputs[2]{};
    if (MevrSeams::StereoDlssPair(frame, outputs)) {
        sources[0] = outputs[0];
        sources[1] = outputs[1];
    }
}
#endif
}
