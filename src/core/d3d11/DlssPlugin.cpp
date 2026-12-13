// SPDX-License-Identifier: MIT
// MEVR-DLSS.dll's exports (core/d3d11/DlssPluginApi.h): mevr::dlss::Stereo (StereoDlss.cpp, NVIDIA's NGX SDK) behind the C
// table the ordinary hosts load. Every exception stops here as an error text.
#include "core/d3d11/DlssPluginApi.h"
#include "core/d3d11/StereoDlss.hpp"

#include <cstring>
#include <exception>
#include <new>

#ifndef MEVR_DLSS_PLUGIN_VERSION
#define MEVR_DLSS_PLUGIN_VERSION "dlss (local build)"
#endif

namespace {
using mevr::dlss::Stereo;

void Fail(char* error, uint32_t size, char const* what) {
    if (!error || !size) return;
    strncpy_s(error, size, what ? what : "unknown error", _TRUNCATE);
}

mevr::dlss::Input In(MevrDlssInput const& i) {
    mevr::dlss::Input out{};
    out.colour = i.colour;
    out.taggedDepthLuma = i.taggedDepthLuma;
    out.cameraGuide = i.cameraGuide;
    out.rasterShift = {i.rasterShift[0], i.rasterShift[1]};
    out.forwardUv = {i.forwardUv[0], i.forwardUv[1]};
    return out;
}

char const* Version() { return MEVR_DLSS_PLUGIN_VERSION; }
uint32_t FixedFovea() { return mevr::dlss::FixedFoveaSupported() ? 1u : 0u; }
void* Create() { return new (std::nothrow) Stereo(); }
void Destroy(void* s) { delete static_cast<Stereo*>(s); }

uint32_t Open(void* s, ID3D11Device* device, MevrDlssGrid const* g, wchar_t const* runtimeDir, wchar_t const* cacheDir,
              char* error, uint32_t size) {
    try {
        if (!s || !g || !runtimeDir || !cacheDir) throw std::invalid_argument("invalid DLSS plugin call");
        mevr::dlss::Grid grid{g->width, g->height, g->targetWidth, g->targetHeight, g->fixedFovea != 0};
        grid.quality = static_cast<mevr::dlss::Quality>(g->quality);
        grid.preset = g->preset;
        static_cast<Stereo*>(s)->Open(device, grid, runtimeDir, cacheDir);
        return 1;
    } catch (std::exception const& e) {
        Fail(error, size, e.what());
        return 0;
    }
}

uint32_t Evaluate(void* s, MevrDlssInput const* pair, uint32_t reset, ID3D11Texture2D** outputs, char* error, uint32_t size) {
    try {
        if (!s || !pair || !outputs) throw std::invalid_argument("invalid DLSS plugin call");
        auto const out = static_cast<Stereo*>(s)->Evaluate({In(pair[0]), In(pair[1])}, reset != 0);
        outputs[0] = out[0];
        outputs[1] = out[1];
        return 1;
    } catch (std::exception const& e) {
        Fail(error, size, e.what());
        return 0;
    }
}

ID3D11Texture2D* EvaluateEye(void* s, int eye, MevrDlssInput const* input, uint32_t reset, char* error, uint32_t size) {
    try {
        if (!s || !input) throw std::invalid_argument("invalid DLSS plugin call");
        return static_cast<Stereo*>(s)->EvaluateEye(eye, In(*input), reset != 0);
    } catch (std::exception const& e) {
        Fail(error, size, e.what());
        return nullptr;
    }
}

void Recommended(void* s, uint32_t* wh) {
    if (!s || !wh) return;
    auto const r = static_cast<Stereo*>(s)->RecommendedInput();
    wh[0] = r[0];
    wh[1] = r[1];
}

void Sharpening(void* s, float scale) {
    if (s) static_cast<Stereo*>(s)->SetSharpening(scale);
}

constexpr MevrDlssApi kApi{MEVR_DLSS_ABI, sizeof(MevrDlssApi), Version, FixedFovea, Create, Destroy, Open,
                           Evaluate,      EvaluateEye,         Recommended, Sharpening};
}  // namespace

extern "C" __declspec(dllexport) MevrDlssApi const* MevrDlssGetApi(uint32_t abi) {
    return abi == MEVR_DLSS_ABI ? &kApi : nullptr;
}
