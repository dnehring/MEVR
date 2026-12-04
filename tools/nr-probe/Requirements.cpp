// SPDX-License-Identifier: GPL-3.0-only
// NGX discovery only. No feature is created and no game or XR session is needed.
#include <windows.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <nvsdk_ngx.h>
#include <cstdio>
#include <filesystem>

using Microsoft::WRL::ComPtr;

static bool Query(IDXGIAdapter* adapter, std::filesystem::path const& directory, bool neural) {
    wchar_t const* paths[] = {directory.c_str()};
    NVSDK_NGX_FeatureCommonInfo info{};
    info.PathListInfo = {paths, 1};
    NVSDK_NGX_FeatureDiscoveryInfo feature{};
    feature.SDKVersion = NVSDK_NGX_Version_API;
    // The NVIDIA Remix NR package defines Feature_DLSSNR as Feature_Reserved18.
    feature.FeatureID = neural ? NVSDK_NGX_Feature_Reserved18 : NVSDK_NGX_Feature_SuperSampling;
    feature.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
    feature.Identifier.v.ProjectDesc = {"6f373888-04fa-4d80-bdc4-13208eb3c70c", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "MEVR"};
    feature.ApplicationDataPath = L".";
    feature.FeatureInfo = &info;
    NVSDK_NGX_FeatureRequirement requirements{};
    auto const result = NVSDK_NGX_D3D12_GetFeatureRequirements(adapter, &feature, &requirements);
    std::printf("  %s: discovery 0x%08x", neural ? "DLSS-NR" : "DLSS-SR", static_cast<unsigned>(result));
    if (NVSDK_NGX_FAILED(result)) {
        std::puts(result == NVSDK_NGX_Result_FAIL_OutOfDate ? " (OutOfDate)" : " (query failed)");
        return false;
    }
    std::printf(", support flags %#x, minimum architecture %#x\n",
        static_cast<unsigned>(requirements.FeatureSupported), requirements.MinHWArchitecture);
    return requirements.FeatureSupported == NVSDK_NGX_FeatureSupportResult_Supported;
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) {
        std::fputs("usage: mevr-nr-requirements <directory with nvngx_dlss.dll> <directory with nvngx_dlssnr.dll>\n", stderr);
        return 2;
    }
    auto const sr = std::filesystem::absolute(argv[1]), nr = std::filesystem::absolute(argv[2]);
    if (!std::filesystem::is_regular_file(sr / L"nvngx_dlss.dll") ||
        !std::filesystem::is_regular_file(nr / L"nvngx_dlssnr.dll")) {
        std::fputs("Missing input runtime in the supplied directory.\n", stderr);
        return 2;
    }
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return 2;
    bool supported = false;
    for (UINT i = 0; ; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        auto const hr = factory->EnumAdapters1(i, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr)) return 2;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) || desc.VendorId != 0x10DE) continue;
        std::printf("DXGI adapter %u: %ls\n", i, desc.Description);
        Query(adapter.Get(), sr, false);
        if (Query(adapter.Get(), nr, true)) supported = true;
    }
    return supported ? 0 : 1;
}
