// SPDX-License-Identifier: MIT
#pragma once
#include <d3d11.h>
#include <array>
#include <filesystem>
#include <memory>

namespace mevr::dlss {
enum class Quality { Quality, Performance, UltraPerformance, DLAA };
bool FixedFoveaSupported();
struct Grid {
    UINT width, height, targetWidth, targetHeight;
    bool fixedFovea;
    Quality quality = Quality::Quality;
    bool operator==(const Grid &) const = default;
};
struct Input {
    ID3D11ShaderResourceView *colour, *taggedDepthLuma, *cameraGuide;
    std::array<float, 2> rasterShift;         // actual image displacement in render pixels, positive down
    std::array<float, 2> forwardUv{.5f, .5f}; // straight ahead in this eye's unjittered projection
};
class Stereo {
  public:
    Stereo();
    ~Stereo();
    // All calls on the immediate context's thread. A failed Open requires a new instance.
    void Open(ID3D11Device *device, Grid grid, const std::filesystem::path &runtimeDir,
              const std::filesystem::path &cacheDir);
    // Outputs are borrowed until the next call. On failure, discard the entire pair.
    std::array<ID3D11Texture2D *, 2> Evaluate(const std::array<Input, 2> &pair, bool reset);
    // One eye with its own feature and history (ME2's alternate frame warping renders one whole eye a frame). The output is
    // borrowed until this eye's next call.
    ID3D11Texture2D *EvaluateEye(int eye, const Input &input, bool reset);
    std::array<UINT, 2> RecommendedInput() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace mevr::dlss
