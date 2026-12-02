// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/VfxDash.hpp"

#include <openxr/openxr.h>

#include <d3d11.h>
#include <d3dcommon.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <string>

// The power VFX's renderer (research/86 sections 8-9, docs/trilogy-plan.md T59): draws a kit's frame (core/vr/VfxDash) into one
// eye's image. One shared module for the three hosts; tools/vfx-preview draws with it offline.
//
// How a frame is drawn (research/86 section 9.6):
//   1. Into an effect buffer of its own (RGBA16F, linear light with no upper limit; alpha what it hides of the scene) and a
//      distortion buffer (RG16F, how far each pixel's picture moves): the arrowhead's lens, the pressure waves and shock
//      fronts, the motes, needles, wisps and shimmer, the ribbons. Each fragment is tested against the eye's linear depth
//      (occlusion and soft edges), and fades out within 0.7 m of the eyes.
//   2. A bloom of the effect buffer (five levels down, then up).
//   3. The composite, over every pixel of the viewport: the scene's picture moved by the distortion (its colours split a
//      little where it moves most), the effect's lights added to the room from the scene's depth (normals from the depth's
//      neighbours), then the effect and its bloom added the way light adds to a picture (the brightest burning to white).
// Without the scene's picture the composite only adds the effect and its bloom over what the target holds.
namespace mevr::host::vfx_draw {

struct Eye {
    XrPosef pose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    XrFovf fov{-0.785f, 0.785f, 0.785f, -0.785f};
    float nearM = 0.05f;
    float farM = 200.0f;
};

// What the eye's image already holds, on the target's own pixel grid (the viewport's size, from (0, 0)): null leaves that part out.
struct Inputs {
    ID3D11ShaderResourceView* sceneColour = nullptr;  // a copy of the eye before the effects, read as linear light (an sRGB view)
    ID3D11ShaderResourceView* sceneDepth = nullptr;   // metres along the eye's view axis (0 or none: far), or the engine's depth:
    // with depthB set, sceneDepth holds the engine's device depth d = depthA + depthB / z, z in game units, depthUnitsPerMetre
    // of them a metre (core/vr/DepthLayer's Range); its top left depthUv of it covers the viewport (read by place, any size).
    float depthA = 0.0f;
    float depthB = 0.0f;
    float depthUnitsPerMetre = 0.0f;
    float depthUv[2] = {1.0f, 1.0f};
    float timeS = 0.0f;
};

// The look's levers (not the kit's: those are vr::vfx::Settings).
struct Look {
    float bloom = 0.9f;          // the bloom added to the effect
    float distortUv = 0.016f;    // a full distortion's offset, as a fraction of the viewport
    float chromatic = 0.18f;     // the colour split, as a fraction of the offset
    float roomLight = 1.0f;      // the effect's light on the room
};

// The renderer's shaders compiled from their HLSL (D3DCompile: about 0.3 s for all, on any thread, no device). The host compiles
// them on a worker thread at its first stereo frame so the first effect never stalls the render thread (2026-11-23: 280 ms).
struct Shaders {
    static constexpr int kCount = 15;
    Microsoft::WRL::ComPtr<ID3DBlob> blobs[kCount];
};
bool CompileShaders(Shaders& out, std::string* error);

class Renderer {
public:
    // Compiles and creates (the preview).
    bool Init(ID3D11Device* device, std::string* error);
    // Creates from shaders already compiled (the host).
    bool Init(ID3D11Device* device, Shaders const& shaders, std::string* error);
    bool Ready() const { return ready_; }
    // Draws into `width` x `height` pixels of `target` at (x, y), as `eye` sees the frame. Every pixel of that viewport is
    // written when `inputs.sceneColour` is given.
    void Draw(ID3D11DeviceContext* context, ID3D11RenderTargetView* target, int x, int y, int width, int height, Eye const& eye,
        Inputs const& inputs, vr::vfx::Frame const& frame, vr::vfx::Settings const& settings, Look const& look = {});

private:
    struct Level {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
        int width = 0, height = 0;
    };
    static constexpr int kBloomLevels = 5;

    bool EnsureSprites(std::size_t count);
    bool EnsureTrails(std::size_t count);
    bool EnsureTargets(int width, int height);
    bool MakeLevel(Level& level, int width, int height, DXGI_FORMAT format);
    bool MakeNoise();
    // The emblems' icons (vr::vfx::Emblem::icon), a 256 px cell each in a 3 x 3 atlas, painted again when a cell's icon changes.
    bool EnsureEmblemAtlas(vr::vfx::Frame const& frame);
    void SetPass(ID3D11DeviceContext* context, Level const& source, Level const& dest, float radius);

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> spriteVs_, trailVs_, shellVs_, waveVs_, fullVs_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> spritePs_, trailPs_, shellPs_, wavePs_, downPs_, upPs_, compositePs_, addPs_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> shellLayout_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants_, pass_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> sprites_, trails_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> spritesView_, trailsView_;
    std::size_t spriteCapacity_ = 0, trailCapacity_ = 0;
    Microsoft::WRL::ComPtr<ID3D11Buffer> shellVertices_, shellIndices_;
    UINT shellIndexCount_ = 0;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> noise_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> noiseView_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> emblemVs_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> emblemPs_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> emblemAtlas_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> emblemAtlasView_;
    std::array<std::int32_t, 9> emblemIcons_{-1, -1, -1, -1, -1, -1, -1, -1, -1};
    Microsoft::WRL::ComPtr<ID3D11SamplerState> linearClamp_, linearWrap_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> raster_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> effectBlend_, opaque_, additive_, premultiplied_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> noDepth_;
    Level effect_, distortion_;
    Level bloom_[kBloomLevels];
    int targetWidth_ = 0, targetHeight_ = 0;
    float shellRadius_ = 0.0f, shellLength_ = 0.0f;
    bool ready_ = false;
};

}  // namespace mevr::host::vfx_draw
