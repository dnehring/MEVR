// SPDX-License-Identifier: MIT
#pragma once
#include <d3d11.h>
#include <array>
#include <filesystem>
#include <memory>

namespace mevr::dlss {
// The ini's dlssSrQuality index: Balanced and Ultra Quality were added last so the saved indices keep their meaning.
// UltraQuality draws 77% per axis (research/78 "Ultra Quality"); DLSS SR has no tier of its own for it, so it runs on
// Quality's feature (whose driver range admits it) or else DLAA's.
enum class Quality { Quality, Performance, UltraPerformance, DLAA, Balanced, UltraQuality };
bool FixedFoveaSupported();
// The mod's hosts (plugin/DlssLoader.cpp, since 0.5.5): whether the DLSS plugin (ASI\ngx\MEVR-DLSS.dll, the release dlss-<N>)
// is installed and speaks this build's interface; loaded on the first ask. Without it every DLSS setting reads as off.
// PluginStatus is the line the log and the menu show. Not in the plugin itself (StereoDlss.cpp is the plugin).
bool Available();
char const* PluginStatus();
struct Grid {
    UINT width, height, targetWidth, targetHeight;
    bool fixedFovea;
    Quality quality = Quality::Quality;
    unsigned preset = 0;   // NVSDK_NGX_DLSS_Hint_Render_Preset: 0 the driver's default (K for DLAA, Quality, Balanced)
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
    // RCAS after DLSS (AMD FidelityFX FSR 1's robust contrast-adaptive sharpening, research/78 "Exhausting DLSS"): its
    // strength as RCAS's linear scale, exp2(-stops) in (0, 1]; 0 leaves DLSS's output as it is.
    void SetSharpening(float scale);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace mevr::dlss
