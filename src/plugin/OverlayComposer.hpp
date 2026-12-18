// SPDX-License-Identifier: MIT
#pragma once

// Unified overlay layer composer for ME2 and ME3 (retiring SequelOverlays, SequelWeaponLayers, and SequelSquadLayers,
// and sharing session/recenter pose cleanup with LE1's HalcyonOverlays). Present thread only.
#include "halcyon/MevrSeams.h"

struct ID3D11Device;

namespace mevr::host::overlay_composer {

// Shared weapon sights and hand reticle layers (replaces SequelWeaponLayers).
unsigned WeaponLayers(MevrSeams::OverlayFrame const& frame, ID3D11Device* device, int reticleMode,
    void const** layersOut, unsigned count, unsigned capacity, bool handAim, bool* ringShown = nullptr) noexcept;

// Shared squad placement arc layer (replaces SequelSquadLayers).
unsigned SquadPlaceLayer(MevrSeams::OverlayFrame const& frame, ID3D11Device* device,
    void const** layersOut, unsigned count, unsigned capacity) noexcept;

// Called on play-space recenter: clears every room-locked overlay pose so nothing strands in the old space.
void Recentered() noexcept;

// Called on XR session create/stop: releases session-bound overlay swapchains and resets room-locked poses.
void ForgetSession() noexcept;

} // namespace mevr::host::overlay_composer
