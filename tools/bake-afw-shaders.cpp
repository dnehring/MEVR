// SPDX-License-Identifier: MIT
#include "core/d3d11/AlternateEyeWarp.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string_view>

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    namespace afw = mevr::d3d11::alternate_eye;
    std::filesystem::path target(argv[1]);
    std::filesystem::create_directories(target.parent_path());
    auto temp = target;
    temp += ".tmp";
    std::ofstream out(temp, std::ios::trunc);
    out << "// Generated from kWarpShader.\n#pragma once\n";
    struct ShaderSpec { char const* entry; char const* profile; };
    ShaderSpec const specs[] = {
        {"Project", "cs_5_0"},
        {"Resolve", "cs_5_0"},
        {"Effects", "cs_5_0"},
        {"Dilate", "cs_5_0"},
        {"FullscreenVS", "vs_5_0"},
        {"ResolveHdrAndDepthPS", "ps_5_0"},
    };
    for (auto const& spec : specs) {
        Microsoft::WRL::ComPtr<ID3DBlob> code, errors;
        auto hr = D3DCompile(afw::kWarpShader, sizeof(afw::kWarpShader) - 1, "AlternateEyeWarp", nullptr,
                             nullptr, spec.entry, spec.profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (FAILED(hr)) {
            if (errors) std::fwrite(errors->GetBufferPointer(), 1, errors->GetBufferSize(), stderr);
            return 2;
        }
        auto bytes = static_cast<unsigned char const*>(code->GetBufferPointer());
        out << "inline constexpr unsigned char kAfw" << spec.entry << "[] = {";
        for (std::size_t i = 0; i < code->GetBufferSize(); ++i) {
            if (i % 24 == 0) out << '\n';
            out << static_cast<unsigned>(bytes[i]) << ',';
        }
        out << "\n};\n";
    }
    out.close();
    if (!out) return 3;
    std::filesystem::rename(temp, target);
    return 0;
}
