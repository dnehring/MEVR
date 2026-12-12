// SPDX-License-Identifier: MIT
#pragma once

#include "core/Hook.hpp"
#include "core/vr/Controllers.hpp"
#include "engine/SkycarSeatFrame.hpp"

#include <d3d11.h>
#include <cstdint>
#include <optional>

namespace mevr::host::skycar {
void InstallAmber(hook::Context& init, ID3D11Device* device, ID3D11DeviceContext* ctx);
void SetCinematicMenu(bool active);

// Runs on the pad merge thread. An empty value leaves the game's steering alone.
std::optional<float> Steering(vr::controllers::State const& hands, bool allowed, unsigned recenters,
                              std::uint64_t now);
void ShowSteering(float stick) noexcept;
// The forward thrust the game is given (the left stick's Y after the merge, -1..1), for the flight display's THRUST bar.
void ShowThrottle(float stick) noexcept;
bool Installed();
bool WantsDepth() noexcept;
bool ReadDriverSeat(vr::skycar_seat::Frame* frame) noexcept;
void DrawEye(ID3D11DeviceContext* context, int eye, ID3D11Texture2D* image,
             XrPosef const& pose, XrFovf const& fov);
void DrawMirror(IDXGISwapChain* swapChain);

} // namespace mevr::host::skycar
