// SPDX-License-Identifier: MIT
#pragma once

#include "ue3/Runtime.hpp"

namespace mevr::game::firewalker_crew {
bool Tick();
void AfterPose(ue3::Object* component);
void Shutdown();
}
