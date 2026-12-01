// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/OtherEyeWedge.hpp"

#include <string>

// Life-size (metric) stereo for Halcyon's two-pass stereo, all three games (research/30; the sequels: section 9): the
// plan for each frame's two render passes (MevrSeams::PlanStereo) and what each frame submitted
// (MevrSeams::NoteStereoSubmit), with the [MEVR-STEREO] log lines. The math is core/vr/MetricStereo; the render-side
// edits are LE1's render_hook.cpp and the sequels' src/halcyon/MevrMetricView.h. Present thread.
namespace mevr::host::metric_stereo {

// For snapshots: the mode, the eye distance (metres, game units), the units per metre, each pass's offset and
// frustum, and what the last frame declared per eye.
std::string StatusJson();

// research/37 (the shown columns): the region of the symmetric window that render pass `pass`'s eye shows, as
// fractions of the viewport (left, top, right, bottom; with a 0.5% margin outward), from the last plan. False when
// nothing is cut (mode 2: each eye renders its own frustum; a symmetric headset; no plan; or the render's own
// window is not the union of the eyes' filled frusta).
bool PassShownFraction(int pass, float out[4]);

// research/37 "The other eye's wedge" ([Performance] otherEyeWedge): in mode 2 (each eye on its own frustum), the other
// render pass's eye frustum in render pass `pass`'s NDC, with the other eye's offset along that pass's view x in game
// units (core/vr/OtherEyeWedge). False outside mode 2, on the cinema screen or before a plan.
bool OtherEyeWedge(int pass, mevr::vr::other_eye_wedge::Range* out);

// research/78 (the per-eye depth layer): the last life-size plan's game units per real metre, as rendered (its eye distance
// in units over the runtime's eye distance in metres: the view's units per metre times the extra depth). False before a
// life-size plan (mode 1 or 2) with a measured eye distance.
bool RenderScale(float* unitsPerRealMetre);

} // namespace mevr::host::metric_stereo
