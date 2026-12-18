// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// MEVR (ME VR Attempt) addition, GPL-3.0: cheap pointer-identity guards for D3D11/DXGI vtable and inline hooks.
// External overlays, Media Foundation, WebView/Chromium and SteamVR helper threads may create their own D3D11 devices,
// deferred contexts or DXGI swapchains in-process; hooks installed on shared COM vtables or d3d11.dll entry points
// must immediately pass foreign objects through untouched.

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;

namespace MevrD3dGuard
{

inline bool IsGameSwapChain(IDXGISwapChain const* swapChain, IDXGISwapChain const* gameSwapChain) noexcept
{
    return swapChain != nullptr && (gameSwapChain == nullptr || swapChain == gameSwapChain);
}

inline bool IsGameDevice(ID3D11Device const* device, ID3D11Device const* gameDevice) noexcept
{
    return device != nullptr && (gameDevice == nullptr || device == gameDevice);
}

inline bool IsGameContext(ID3D11DeviceContext const* context, ID3D11DeviceContext const* gameContext) noexcept
{
    return context != nullptr && (gameContext == nullptr || context == gameContext);
}

} // namespace MevrD3dGuard
