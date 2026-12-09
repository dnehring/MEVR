// SPDX-License-Identifier: MIT
#pragma once

#include <d3d11.h>

// A mip bias on the game's own texture samplers while DLSS Super Resolution reconstructs the eyes (research/78 "Exhausting
// DLSS"): NVIDIA's guide asks for log2(render width / output width) - 1, so jittered frames keep a texture's finer mips for
// DLSS to resolve. d3d11's PSSetSamplers is hooked once with MinHook (never removed: this game calls it through a pointer it
// kept, past the vtable). A call from the game's own code (the return address inside the exe's image) on the game's context
// gets a biased copy of each sampler with mips; everything else (our passes, NGX, another device's context such as Virtual Desktop's) passes straight through. Render
// thread only. [Stereo] dlssMipBias (0 off, "auto", or a number from -4 to 0), read by plugin/DepthLayer's TuneSr.
namespace mevr::host::mip_bias {

// Patches the game's context once (idempotent); the bias takes effect from the next call the game makes.
void Install(ID3D11DeviceContext* gameContext) noexcept;
// 0 passes every sampler through; a change throws the biased copies away and makes them again at the new bias.
void SetBias(float bias) noexcept;
float Bias() noexcept;

} // namespace mevr::host::mip_bias
