// SPDX-License-Identifier: MIT
// The DLSS plugin's interface (MEVR-DLSS.dll, its own release dlss-<N> since 0.5.5): every game's ordinary host loads it from
// ASI\ngx\ when it is there, beside NVIDIA's nvngx_dlss.dll, and drives mevr::dlss::Stereo through it
// (core/d3d11/StereoDlssProxy.cpp). The plugin is StereoDlss.cpp built with NVIDIA's NGX SDK (and CheekyFoveatedDLSS when
// fixed foveation is in), so the mod itself builds and ships without the SDK, and a DLSS release outlives the mod's versions.
//
// Plain C across the boundary: D3D11 interface pointers, numbers and an error text; nothing that throws. A change to any of
// these structs or functions is a new kMevrDlssAbi: the host then refuses the plugin ("DLSS plugin interface N, this build
// needs M") and the menu shows DLSS as not installed, never a call into a layout it doesn't know.
#pragma once

#include <d3d11.h>
#include <stdint.h>

#define MEVR_DLSS_ABI 1u
#define MEVR_DLSS_EXPORT_NAME "MevrDlssGetApi"

extern "C" {

struct MevrDlssGrid {
    uint32_t width, height, targetWidth, targetHeight;
    uint32_t fixedFovea;  // 0 or 1
    uint32_t quality;     // mevr::dlss::Quality
    uint32_t preset;      // NVSDK_NGX_DLSS_Hint_Render_Preset, 0 the driver's
};

struct MevrDlssInput {
    ID3D11ShaderResourceView *colour, *taggedDepthLuma, *cameraGuide;
    float rasterShift[2];
    float forwardUv[2];
};

// Each call that can fail returns 0 and writes a NUL-terminated reason into `error` (at most errorSize bytes, truncated).
struct MevrDlssApi {
    uint32_t abi;   // MEVR_DLSS_ABI
    uint32_t size;  // sizeof(MevrDlssApi)
    char const* (*Version)();                  // the plugin's own, e.g. "dlss-1 (0.5.5+abcdef0)"
    uint32_t (*FixedFoveaSupported)();
    void* (*Create)();
    void (*Destroy)(void* stereo);
    uint32_t (*Open)(void* stereo, ID3D11Device* device, MevrDlssGrid const* grid, wchar_t const* runtimeDir,
                     wchar_t const* cacheDir, char* error, uint32_t errorSize);
    uint32_t (*Evaluate)(void* stereo, MevrDlssInput const* pair /* [2] */, uint32_t reset, ID3D11Texture2D** outputs /* [2] */,
                         char* error, uint32_t errorSize);
    ID3D11Texture2D* (*EvaluateEye)(void* stereo, int eye, MevrDlssInput const* input, uint32_t reset, char* error,
                                    uint32_t errorSize);  // nullptr on failure
    void (*RecommendedInput)(void* stereo, uint32_t* widthHeight /* [2] */);
    void (*SetSharpening)(void* stereo, float scale);
};

// The plugin's one export: its table when it speaks `abi`, else nullptr.
typedef MevrDlssApi const* (*MevrDlssGetApiFn)(uint32_t abi);
__declspec(dllexport) MevrDlssApi const* MevrDlssGetApi(uint32_t abi);

}  // extern "C"
