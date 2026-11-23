// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/VfxDash.hpp"

#include <openxr/openxr.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <string>

// The power VFX's renderer (research/86 sections 8-9, docs/trilogy-plan.md T59): draws a kit's frame (core/vr/VfxDash: sparks
// and speed-stretched kite shards, the arrowhead's shells with a pass that bends the eye image behind them, the landing ring)
// into one eye's image, each fragment tested against that eye's linear depth (occlusion and soft edges). One shared module for
// the three hosts; tools/vfx-preview draws with it offline. Premultiplied output: emission adds, the shards' dark bodies cover.
namespace mevr::host::vfx_draw {

struct Eye {
    XrPosef pose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    XrFovf fov{-0.785f, 0.785f, 0.785f, -0.785f};
    float nearM = 0.05f;
    float farM = 200.0f;
};

// What the eye's image already holds, on the target's own pixel grid (Load by pixel): null leaves that part out.
struct Inputs {
    ID3D11ShaderResourceView* sceneColour = nullptr;  // a copy of the eye before the effects: the arrowhead's bend samples it
    ID3D11ShaderResourceView* sceneDepth = nullptr;   // R32_FLOAT, metres along the eye's view axis (0 or none: far)
    float timeS = 0.0f;
};

class Renderer {
public:
    bool Init(ID3D11Device* device, std::string* error);
    bool Ready() const { return ready_; }
    // Draws into `width` x `height` pixels of `target` at (x, y), as `eye` sees the frame. The inputs' textures share that grid
    // from (0, 0) of the viewport.
    void Draw(ID3D11DeviceContext* context, ID3D11RenderTargetView* target, int x, int y, int width, int height, Eye const& eye,
        Inputs const& inputs, vr::vfx::Frame const& frame, vr::vfx::Settings const& settings);

private:
    bool EnsureSprites(ID3D11Device* device, std::size_t count);

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> spriteVs_, shellVs_, ringVs_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> spritePs_, shellPs_, warpPs_, ringPs_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> shellLayout_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> sprites_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> spritesView_;
    std::size_t spriteCapacity_ = 0;
    Microsoft::WRL::ComPtr<ID3D11Buffer> shellVertices_, shellIndices_;
    UINT shellIndexCount_ = 0;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> raster_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> premultiplied_, alpha_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> noDepth_;
    float shellRadius_ = 0.0f, shellLength_ = 0.0f;
    bool ready_ = false;
};

}  // namespace mevr::host::vfx_draw
