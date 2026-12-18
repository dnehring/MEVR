// SPDX-License-Identifier: MIT
#pragma once

#include "core/d3d11/StateGuard.hpp"

// Alias onto the shared D3D11 StateGuard (saves/restores GS/HS/DS and clears SRVs before restoring RTVs).
namespace mevr::menu {

using StateGuard = mevr::d3d11::StateGuard;

} // namespace mevr::menu
