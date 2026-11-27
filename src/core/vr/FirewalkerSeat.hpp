// SPDX-License-Identifier: MIT
#pragma once

#include "engine/XrToUnreal.hpp"

namespace mevr::vr::firewalker_seat {

// Evaluated v042 driver rig retained by v055. Chassis-local centimetres from
// the camera attachment, in Unreal forward/right/up order. H-point is the
// midpoint of the two upper-leg joints used by the Mako seated solver.
inline constexpr engine::UnrealVector hips{7.86, 0, -71.31};
inline constexpr engine::UnrealVector knees[]{{47.59, -15.69, -51.22}, {47.33, 15.68, -50.71}};
inline constexpr engine::UnrealVector ankles[]{{87.71, -17.50, -70.97}, {87.51, 17.50, -70.37}};
// Mako V1's bar principal axis and stick centre-line fit on the evaluated
// Hammerhead handles. The grip point is projected onto each measured line.
inline constexpr engine::UnrealVector grips[]{{43.43955, -30.76106, -39.29549}, {36.90776, 33.89485, -35.75115}};
inline constexpr engine::UnrealVector axes[]{{-.10061, .99487, .01054}, {.43536, -.02030, .90003}};

} // namespace mevr::vr::firewalker_seat
