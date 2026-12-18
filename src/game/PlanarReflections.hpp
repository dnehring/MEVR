// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/SceneCaptureScope.hpp"

#include <cstdint>
#include <string>

// Unified planar reflection manager (merging game/Reflections + game/CaptureHold; research/128, every game).
// Walks Engine.SceneCaptureReflectComponent once via sliced object scanning and applies:
//   - when hostOwnsVr == false (standalone/flat VR): raises FrameRate to 1000 Hz, saving each component's
//     original FrameRate so Shutdown(false) restores it cleanly;
//   - when hostOwnsVr == true: applies [Performance] captureHoldM distance gating and [Performance]
//     planarReflections = 0 black-look + HostServices v57 blanked capture publication.
// Shutdown(exiting) restores BOTH FrameRate and enabled/blanked look when !exiting && ue3::runtime::Up().
namespace mevr::game::planar_reflections {

using BlankedPublisher = void (*)(vr::scene_capture::BlankedTarget const* list, std::uint32_t count);

bool TryStartup(bool hostOwnsVr);
void Tick(float deltaSeconds, bool hostOwnsVr, BlankedPublisher publishBlanked = nullptr);
std::string Status();
void LogStats();
void ReleaseAll();
void Shutdown(bool exiting = false);

} // namespace mevr::game::planar_reflections
