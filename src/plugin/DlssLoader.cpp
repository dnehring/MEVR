// SPDX-License-Identifier: MIT
// mevr::dlss::Stereo in every game's host (since 0.5.5): the DLSS plugin, ASI\ngx\MEVR-DLSS.dll beside NVIDIA's
// nvngx_dlss.dll, both from the release dlss-<N> that MEVR Setup installs when the player picks DLSS. The mod no longer builds
// with NVIDIA's SDK; this file loads the plugin on the first ask (core/d3d11/DlssPluginApi.h) and turns its error texts back
// into the exceptions StereoDlss.hpp's callers (plugin/DepthLayer) have always handled. Without the plugin, or with one of
// another interface, Available() is false and Open throws: DLSS stays off for the session as when its runtime was missing.
#include "core/d3d11/StereoDlss.hpp"
#include "core/d3d11/DlssPluginApi.h"

#include "core/Log.hpp"
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "engine/SettingsFile.hpp"

#include <Windows.h>

#include <format>
#include <mutex>
#include <stdexcept>
#include <string>

namespace mevr::dlss {
namespace {
struct Plugin {
    MevrDlssApi const* api = nullptr;
    std::string status = "not checked";
};

Plugin const& Load() {
    static Plugin plugin;
    static std::once_flag once;
    std::call_once(once, [] {
        auto const path = engine::AsiDir() / L"ngx" / L"MEVR-DLSS.dll";
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec)) {
            plugin.status = "not installed (no ngx\\MEVR-DLSS.dll: MEVR Setup's DLSS option installs it)";
            log::Info("DLSS plugin: {}", plugin.status);
            return;
        }
        // Its folder first for its own dependencies (NVIDIA's runtime beside it is loaded by NGX from the path Open gives).
        HMODULE const module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module) {
            plugin.status = std::format("not loaded (error {})", GetLastError());
            log::Warn("DLSS plugin: {}", plugin.status);
            return;
        }
        auto const get = reinterpret_cast<MevrDlssGetApiFn>(GetProcAddress(module, MEVR_DLSS_EXPORT_NAME));
        MevrDlssApi const* api = get ? get(MEVR_DLSS_ABI) : nullptr;
        if (!api || api->abi != MEVR_DLSS_ABI || api->size < sizeof(MevrDlssApi)) {
            plugin.status = std::format("refused: it doesn't speak this build's interface {} (update DLSS with MEVR Setup)", MEVR_DLSS_ABI);
            log::Warn("DLSS plugin: {}", plugin.status);
            return;   // the module stays loaded: nothing of it is called
        }
        plugin.api = api;
        plugin.status = std::format("{} (interface {})", api->Version ? api->Version() : "unknown version", MEVR_DLSS_ABI);
        log::Info("DLSS plugin: loaded ngx\\MEVR-DLSS.dll, {}", plugin.status);
    });
    return plugin;
}

MevrDlssApi const& Api() {
    auto const& p = Load();
    if (!p.api) throw std::runtime_error("the DLSS plugin is " + p.status);
    return *p.api;
}

MevrDlssInput In(Input const& i) {
    return MevrDlssInput{i.colour, i.taggedDepthLuma, i.cameraGuide, {i.rasterShift[0], i.rasterShift[1]},
                         {i.forwardUv[0], i.forwardUv[1]}};
}
}  // namespace

bool Available() { return Load().api != nullptr; }
char const* PluginStatus() { return Load().status.c_str(); }
bool FixedFoveaSupported() {
    auto const& p = Load();
    return p.api && p.api->FixedFoveaSupported() != 0;
}

struct Stereo::Impl {
    void* stereo = nullptr;
    ~Impl() {
        // Never tear down NGX/D3D11 features during DLL_PROCESS_DETACH (OS Loader Lock).
        if (stereo && !mevr::d3d11::resources::ProcessExiting()) Api().Destroy(stereo);
    }
};

Stereo::Stereo() : impl_(std::make_unique<Impl>()) {}
Stereo::~Stereo() = default;

void Stereo::Open(ID3D11Device* device, Grid grid, std::filesystem::path const& runtimeDir, std::filesystem::path const& cacheDir) {
    auto const& api = Api();
    if (!impl_->stereo) impl_->stereo = api.Create();
    if (!impl_->stereo) throw std::runtime_error("the DLSS plugin couldn't make its state");
    MevrDlssGrid const g{grid.width, grid.height, grid.targetWidth, grid.targetHeight, grid.fixedFovea ? 1u : 0u,
                         static_cast<uint32_t>(grid.quality), grid.preset};
    char error[512]{};
    if (!api.Open(impl_->stereo, device, &g, runtimeDir.c_str(), cacheDir.c_str(), error, sizeof error)) throw std::runtime_error(error);
}

std::array<ID3D11Texture2D*, 2> Stereo::Evaluate(std::array<Input, 2> const& pair, bool reset) {
    auto const& api = Api();
    MevrDlssInput const in[2]{In(pair[0]), In(pair[1])};
    ID3D11Texture2D* out[2]{};
    char error[512]{};
    if (!impl_->stereo || !api.Evaluate(impl_->stereo, in, reset ? 1u : 0u, out, error, sizeof error))
        throw std::runtime_error(impl_->stereo ? error : "DLSS evaluated before it opened");
    return {out[0], out[1]};
}

ID3D11Texture2D* Stereo::EvaluateEye(int eye, Input const& input, bool reset) {
    auto const& api = Api();
    MevrDlssInput const in = In(input);
    char error[512]{};
    ID3D11Texture2D* const out = impl_->stereo ? api.EvaluateEye(impl_->stereo, eye, &in, reset ? 1u : 0u, error, sizeof error) : nullptr;
    if (!out) throw std::runtime_error(impl_->stereo ? error : "DLSS evaluated before it opened");
    return out;
}

std::array<UINT, 2> Stereo::RecommendedInput() const {
    uint32_t wh[2]{};
    if (impl_->stereo) Api().RecommendedInput(impl_->stereo, wh);
    return {wh[0], wh[1]};
}

void Stereo::SetSharpening(float scale) {
    if (impl_->stereo) Api().SetSharpening(impl_->stereo, scale);
}

}  // namespace mevr::dlss
