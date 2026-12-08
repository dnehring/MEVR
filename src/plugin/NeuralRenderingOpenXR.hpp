// SPDX-License-Identifier: MIT
#pragma once

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

namespace mevr::host::neural_xr {

inline constexpr wchar_t kHost[] = L"CheekyFoveatedDLSSHost.dll";
inline constexpr wchar_t kRuntime[] = L"CheekyFoveatedDLSSRuntime.dll";
inline constexpr wchar_t kManifest[] = L"XR_APILAYER_CHEEKY_foveated_dlss.json";
inline constexpr char kLayer[] = "XR_APILAYER_CHEEKY_foveated_dlss";
inline std::filesystem::path gameDirectory;

using Snapshot = bool (*)(char*, std::uint32_t);
using Command = bool (*)(std::uint64_t, char const*);
inline Snapshot snapshot = nullptr;
inline Command command = nullptr;
inline std::uint64_t attachment = 0;
inline std::atomic<bool> ready{false};
inline std::atomic<bool> startupFailed{false};

// Cheeky v0.7.0, shared/runtime_host_api.hpp. Universal NR uses the layer's per-eye
// D3D12 context. MEVR does not need Cheeky's standalone swapchain and overlay hooks.
struct RuntimeStart {
    std::uint32_t size{sizeof(RuntimeStart)};
    std::uint32_t abi{1};
    wchar_t const* configDirectory{};
    std::uint32_t renderer{};
    void* device{};
    void* queue{};
    std::uint64_t* attachment{};
    std::uint32_t host{1};
};
static_assert(sizeof(RuntimeStart) == 56);

inline bool Start(std::filesystem::path const& dir) {
    if (GetModuleHandleW(kHost)) return false;
    if (attachment) return true;
    if (GetModuleHandleW(kRuntime)) return false;  // An existing external integration owns it.
    using StartFn = bool (*)(RuntimeStart const*);
    auto const module = LoadLibraryExW((dir / kRuntime).c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return false;
    auto const start = reinterpret_cast<StartFn>(GetProcAddress(module, "CheekyRuntime_Start"));
    snapshot = reinterpret_cast<Snapshot>(GetProcAddress(module, "CheekyRuntime_Snapshot"));
    command = reinterpret_cast<Command>(GetProcAddress(module, "CheekyRuntime_Command"));
    RuntimeStart args;
    args.configDirectory = dir.c_str();
    args.attachment = &attachment;
    if (!start || !snapshot || !command || !start(&args)) {
        FreeLibrary(module);
        return false;
    }
    return true;
}

class LayerPath {
public:
    explicit LayerPath(std::wstring const& directory) {
        DWORD const size = GetEnvironmentVariableW(key_, nullptr, 0);
        if (size) {
            previous_.resize(size);
            DWORD const read = GetEnvironmentVariableW(key_, previous_.data(), size);
            if (read >= size) return;
            previous_.resize(read);
        }
        auto const path = previous_.empty() ? directory : directory + L";" + previous_;
        applied = SetEnvironmentVariableW(key_, path.c_str()) != FALSE;
    }
    ~LayerPath() { if (applied) SetEnvironmentVariableW(key_, previous_.empty() ? nullptr : previous_.c_str()); }
    LayerPath(LayerPath const&) = delete;
    LayerPath& operator=(LayerPath const&) = delete;
    bool applied = false;

private:
    static constexpr wchar_t key_[] = L"XR_API_LAYER_PATH";
    std::wstring previous_;
};

template <class Create, class Info, class Instance, class Log>
auto CreateInstance(Create create, Info const& info, Instance* instance, Log log) {
    if (!gameDirectory.empty() && info.enabledApiLayerCount == 0) {
        auto const dir = gameDirectory / L"MEVR-NeuralRendering";
        std::error_code ec;
        auto present = [&](wchar_t const* file) { return std::filesystem::is_regular_file(dir / file, ec); };
        if (present(kManifest)) {
            startupFailed.store(true, std::memory_order_release);
            if (present(L"CheekyFoveatedDLSS.ini") && present(L"CheekyOpenXRLayer.dll") && present(L"nvngx_dlssnr.dll") &&
                present(kRuntime) && Start(dir)) {
                LayerPath path(dir.wstring());
                if (path.applied) {
                    char const* layers[]{kLayer};
                    auto options = info;
                    options.enabledApiLayerCount = 1;
                    options.enabledApiLayerNames = layers;
                    Instance candidate{};
                    auto const result = create(&options, &candidate);
                    if (result >= 0) {
                        *instance = candidate;
                        startupFailed.store(false, std::memory_order_release);
                        ready.store(true, std::memory_order_release);
                        log("DLSS 5 Neural Rendering OpenXR layer loaded");
                        return result;
                    }
                    log("DLSS 5 OpenXR instance creation returned " + std::to_string(static_cast<int>(result)) + ". Retrying the normal VR path.");
                }
            } else if (!GetModuleHandleW(kHost)) {
                log("DLSS 5 Neural Rendering runtime could not start");
            }
        }
    }
    ready.store(false, std::memory_order_release);
    return create(&info, instance);
}

} // namespace mevr::host::neural_xr
