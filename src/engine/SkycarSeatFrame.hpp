// SPDX-License-Identifier: MIT
#pragma once

#include "engine/XrToUnreal.hpp"

#include <cstdint>

namespace mevr::vr::skycar_seat {

// Native Unreal centimetres. The axes map the model's forward, right and up into the world.
// Held bits are ordered by physical hand, even when the gun is assigned to the left hand.
struct Frame {
    std::uintptr_t taxi{};
    float eye[3]{};
    float axes[3][3]{};
    float grip[2][3]{};
    float tangent[2][3]{};
    engine::TrackingFrame tracking{};
    unsigned held{};
};

using ReadFrame = bool (*)(Frame*);

} // namespace mevr::vr::skycar_seat
