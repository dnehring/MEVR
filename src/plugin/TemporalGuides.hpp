// SPDX-License-Identifier: MIT
#pragma once
#include "plugin/DepthCapture.hpp"

namespace mevr::host::depth_layer {

struct GuideSample {
    ID3D11Texture2D *texture{};
    std::uint64_t previousPair{}, pair{};
    std::array<float, 2> previousJitter{}, jitter{}; // render pixels, positive down
    ID3D11ShaderResourceView *colour{}, *depthLuma{}, *motion{}; // borrowed until next Draw
    int dlssMode{}; // nonzero when this pair supplied the SR eye copy
};

// Runs inside the depth pass's saved graphics state, using its fullscreen VS, raster and topology.
// One instance per logical eye. The ping-pong images keep only the last rendered frame as input.
class TemporalGuides {
  public:
    // `stride`: how many frames back the eye's previous image may be (2 with ME2's alternate frame warping, where the
    // game renders each whole eye every other frame).
    GuideSample Draw(ID3D11Device *device, MevrSeams::DepthLayerFrame const &frame, int pass,
                     capture::EyeDepth const &eye, std::uint64_t submit, std::uint64_t epoch, float unitsPerMetre,
                     std::uint64_t stride = 1);
    void Shutdown() { *this = {}; }

  private:
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    struct Surface {
        Ptr<ID3D11Texture2D> texture;
        Ptr<ID3D11RenderTargetView> target;
        Ptr<ID3D11ShaderResourceView> input;
    };
    bool Prepare(ID3D11Device *device, UINT width, UINT height);
    ID3D11ShaderResourceView *ColourView(ID3D11Texture2D *texture, DXGI_FORMAT format);
    struct ColourBank {
        ID3D11Texture2D *texture{}; // owned by the view
        Ptr<ID3D11ShaderResourceView> view;
    };
    std::array<ColourBank, 3> colours_{}; // LE1 rotates between three published texture banks
    std::size_t nextColour_{};
    Ptr<ID3D11Texture2D> colourCopy_;
    DXGI_FORMAT colourCopyFormat_ = DXGI_FORMAT_UNKNOWN;
    Ptr<ID3D11Device> device_;
    Ptr<ID3D11PixelShader> shader_;
    Ptr<ID3D11Buffer> constants_;
    Surface history_[2], guide_;
    UINT width_{}, height_{}, bank_{};
    bool ready_{};
    std::uint64_t retryAtMs_{};
    std::uint64_t submit_{}, epoch_{}, pair_{}, world_{};
    vr::motion_capture::View view_{};
    float infinity_{};
    std::array<float, 2> jitter_{};
};
} // namespace mevr::host::depth_layer
