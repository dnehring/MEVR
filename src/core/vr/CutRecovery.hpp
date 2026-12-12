// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/ConversationWorld.hpp"
#include <cmath>

namespace mevr::vr::conversation_world {

// A nearby extra is weak support for sending the player to a distant, floorless
// mark while the entire visible conversation is still beside the player.
inline bool KeepLocalCast(OpeningFacts const& mark, bool castKnownLocal, bool recentBlack) {
    return castKnownLocal && !recentBlack && !mark.coveredByBlack && !mark.floorAtMark &&
           mark.markUnits > 1000.0 && mark.peopleNearMark > 0;
}

// Development comparison only. During the fade keep the normal hide/show dwell frozen.
// The flat head distance alone can misidentify a vertical move as a settled pose.
inline bool MayResumeDrive(HeadDriveFacts const& facts, HeadDriveState const& state, double gap3dM,
    HeadDriveLimits const& limits = {}) {
    return facts.dip && facts.scene && facts.withHim && !facts.seated && !state.hidden &&
           std::isfinite(gap3dM) && gap3dM >= 0.0 && gap3dM < limits.showBelowM;
}

} // namespace mevr::vr::conversation_world
