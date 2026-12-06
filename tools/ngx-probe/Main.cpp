// SPDX-License-Identifier: MIT
#include "core/d3d11/StereoDlss.hpp"
#include <wrl/client.h>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace {
unsigned Green(unsigned x, unsigned y) { return (x / 23 ^ y / 17) & 1 ? 130u : 80u; }
float BilinearGreen(unsigned x, unsigned y, mevr::dlss::Grid const& grid) {
    float sx = std::clamp((x + .5f) * grid.width / grid.targetWidth - .5f, 0.f, float(grid.width - 1));
    float sy = std::clamp((y + .5f) * grid.height / grid.targetHeight - .5f, 0.f, float(grid.height - 1));
    auto ix = static_cast<unsigned>(sx), iy = static_cast<unsigned>(sy);
    float fx = sx - ix, fy = sy - iy;
    return std::lerp(std::lerp(float(Green(ix, iy)), float(Green(ix + 1, iy)), fx),
                     std::lerp(float(Green(ix, iy + 1)), float(Green(ix + 1, iy + 1)), fx), fy);
}
void Check(HRESULT r) {
    if (FAILED(r))
        throw std::runtime_error("D3D11 probe resource operation failed");
}
ComPtr<ID3D11ShaderResourceView> Input(ID3D11Device *d, UINT w, UINT h, DXGI_FORMAT f, UINT stride, void *pixels) {
    D3D11_TEXTURE2D_DESC t{};
    t.Width = w;
    t.Height = h;
    t.ArraySize = t.MipLevels = t.SampleDesc.Count = 1;
    t.Format = f;
    t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels, w * stride, 0};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    Check(d->CreateTexture2D(&t, &data, &texture));
    Check(d->CreateShaderResourceView(texture.Get(), nullptr, &view));
    return view;
}
void Verify(ID3D11Device *d, ID3D11DeviceContext *ctx, ID3D11Texture2D *out, int eye, int frame, mevr::dlss::Grid const& grid) {
    D3D11_TEXTURE2D_DESC t{};
    out->GetDesc(&t);
    t.Usage = D3D11_USAGE_STAGING;
    t.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    t.BindFlags = 0;
    ComPtr<ID3D11Texture2D> read;
    Check(d->CreateTexture2D(&t, nullptr, &read));
    ctx->CopyResource(read.Get(), out);
    D3D11_MAPPED_SUBRESOURCE map{};
    Check(ctx->Map(read.Get(), 0, D3D11_MAP_READ, 0, &map));
    unsigned worst = 0;
    unsigned interior = 0, different = 0, peripheralError = 0;
    float centreU = eye ? .39f : .61f;
    for (unsigned y = 3; y < t.Height - 3; y += 3)
        for (unsigned x = 3; x < t.Width - 3; x += 3) {
            float dx = (x / float(t.Width) - centreU) / .275f, dy = (y / float(t.Height) - .45f) / .225f;
            float radiusSquared = dx * dx + dy * dy;
            auto *pixel = static_cast<unsigned char *>(map.pData) + y * map.RowPitch + x * 4;
            unsigned err =
                static_cast<unsigned>(std::lround(std::abs(pixel[1] - BilinearGreen(x, y, grid))));
            if (radiusSquared < .55f) {
                ++interior;
                different += err > 2;
            }
            if (radiusSquared > 1.05f)
                peripheralError = (std::max)(peripheralError, err);
        }
    for (unsigned y : {t.Height / 8, t.Height / 2})
        for (unsigned x : {t.Width / 8, t.Width / 2}) {
            auto *p = static_cast<unsigned char *>(map.pData) + y * map.RowPitch + x * 4;
            // All four flat patches have predictable red/blue channels. This tests both the crop
            // and periphery, a left/right swap and whether this frame's colour reached the output.
            int r = eye ? 28 : 140 + frame * 12;
            int b = eye ? 140 + frame * 12 : 28;
            worst = (std::max)(worst, static_cast<unsigned>((std::max)(std::abs(p[0] - r), std::abs(p[2] - b))));
        }
    ctx->Unmap(read.Get(), 0);
    std::printf("%s frame=%d eye=%d maxChannelError=%u interiorDifferent=%u/%u maxOuterError=%u\n",
                grid.fixedFovea ? "fixed" : "full", frame, eye, worst, different, interior, peripheralError);
    if (worst > 18 || (frame == 3 && worst > 2) || (!different && frame > 0) || (grid.fixedFovea && peripheralError > 1))
        throw std::runtime_error("incorrect SR eye, centre reconstruction, or fixed-crop periphery");
}
// These two bands have a known continuous luminance signal along different axes. Render each
// input at its actual raster shift, then compare the reconstructed centres to the analytic target.
float Wave(float coordinate) {
    return 128.f + 58.f * std::sin(coordinate * 1.13f) + 29.f * std::sin(coordinate * .37f);
}
void JitterCheck(mevr::dlss::Stereo &sr, ID3D11Device *device, ID3D11DeviceContext *ctx, ID3D11ShaderResourceView *z,
                 ID3D11ShaderResourceView *mv, mevr::dlss::Grid grid) {
    constexpr std::array<std::array<float, 2>, 4> shifts{{{-.25f, -.25f}, {.25f, .25f}, {.25f, -.25f}, {-.25f, .25f}}};
    std::array<std::array<double, 2>, 2> errors{};
    std::array<unsigned, 2> samples{};
    for (int run = 0; run < 2; ++run) {
        for (int frame = 0; frame < 16; ++frame) {
            const auto shift = shifts[frame % 4];
            std::vector<UINT> pixels(grid.width * grid.height);
            for (UINT y = 0; y < grid.height; ++y)
                for (UINT x = 0; x < grid.width; ++x) {
                    float wave = y < grid.height / 2 ? Wave(x + .5f - shift[0]) : Wave(y + .5f - shift[1]);
                    pixels[y * grid.width + x] = 0xff000000u | (0x10101u * static_cast<UINT>(std::lround(wave)));
                }
            auto image = Input(device, grid.width, grid.height, DXGI_FORMAT_R8G8B8A8_UNORM, 4, pixels.data());
            std::array<mevr::dlss::Input, 2> pair{};
            for (int e = 0; e < 2; ++e) {
                float sign = e == run ? 1.f : -1.f;
                pair[e] = {image.Get(), z, mv, {shift[0] * sign, shift[1] * sign}};
            }
            auto output = sr.Evaluate(pair, frame == 0);
            if (frame < 12)
                continue;
            for (int e = 0; e < 2; ++e) {
                D3D11_TEXTURE2D_DESC d{};
                output[e]->GetDesc(&d);
                d.Usage = D3D11_USAGE_STAGING;
                d.BindFlags = 0;
                d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                ComPtr<ID3D11Texture2D> read;
                Check(device->CreateTexture2D(&d, nullptr, &read));
                ctx->CopyResource(read.Get(), output[e]);
                D3D11_MAPPED_SUBRESOURCE map{};
                Check(ctx->Map(read.Get(), 0, D3D11_MAP_READ, 0, &map));
                for (UINT y = 10; y < d.Height - 10; y += 3)
                    for (UINT x = 10; x < d.Width - 10; x += 3) {
                        if (std::abs(int(y) - int(d.Height / 2)) < 10)
                            continue;
                        int axis = y < d.Height / 2 ? 0 : 1;
                        float truth =
                            axis ? Wave((y + .5f) * grid.height / d.Height) : Wave((x + .5f) * grid.width / d.Width);
                        auto pixel = static_cast<unsigned char *>(map.pData)[y * map.RowPitch + x * 4];
                        errors[e != run][axis] += std::abs(pixel - truth);
                        if (e == run)
                            ++samples[axis];
                    }
                ctx->Unmap(read.Get(), 0);
            }
        }
    }
    bool passed = true;
    for (int axis = 0; axis < 2; ++axis) {
        std::printf("axis %c mean absolute luma error, backend sign %.3f, flipped sign %.3f\n", 'X' + axis,
                    errors[0][axis] / samples[axis], errors[1][axis] / samples[axis]);
        passed = passed && errors[0][axis] < errors[1][axis];
    }
    if (!passed)
        throw std::runtime_error("SR jitter sign did not reconstruct the reference on both axes");
}
} // namespace
int wmain(int argc, wchar_t **argv) try {
    if (argc != 3 && argc != 4 && argc != 8)
        throw std::runtime_error("usage: mevr-ngx-probe <runtime-directory> <full|fixed|jitter> "
                                 "[quality|performance|ultra|dlaa [input-width input-height output-width output-height]]");
    std::wstring mode = argv[2];
    if (mode != L"full" && mode != L"fixed" && mode != L"jitter")
        throw std::runtime_error("invalid SR mode");
    mevr::dlss::Grid grid{640, 480, 960, 720, mode == L"fixed"};
    if (argc >= 4) {
        const std::wstring tier = argv[3];
        if (tier == L"performance" || tier == L"ultra" || tier == L"dlaa") {
            grid.quality = tier == L"performance" ? mevr::dlss::Quality::Performance :
                           tier == L"ultra" ? mevr::dlss::Quality::UltraPerformance : mevr::dlss::Quality::DLAA;
            const UINT ratio = tier == L"performance" ? 2 : tier == L"ultra" ? 3 : 1;
            grid.targetWidth = grid.width * ratio;
            grid.targetHeight = grid.height * ratio;
        } else if (tier != L"quality") {
            throw std::runtime_error("invalid quality tier");
        }
    }
    if (argc == 8) {
        auto const dimension = [](std::wstring_view arg) {
            auto const text = std::wstring(arg);
            size_t consumed = 0;
            auto const value = std::stoul(text, &consumed);
            if (consumed != text.size() || value == 0 || value > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
                throw std::runtime_error("invalid probe grid dimension");
            return static_cast<UINT>(value);
        };
        grid.width = dimension(argv[4]);
        grid.height = dimension(argv[5]);
        grid.targetWidth = dimension(argv[6]);
        grid.targetHeight = dimension(argv[7]);
    }
    ComPtr<ID3D11Device> d;
    ComPtr<ID3D11DeviceContext> ctx;
    Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, nullptr,
                            &ctx));
    mevr::dlss::Stereo sr;
    sr.Open(d.Get(), grid, std::filesystem::absolute(argv[1]),
            std::filesystem::temp_directory_path() / L"MEVR-ngx-probe");
    auto rec = sr.RecommendedInput();
    std::printf("Input %ux%u, output %ux%u, recommended model input %ux%u\n",
                grid.width, grid.height, grid.targetWidth, grid.targetHeight, rec[0], rec[1]);
    UINT n = grid.width * grid.height;
    std::vector<float> z(n * 2, .5f), mv(n * 4, 0.f);
    auto depth = Input(d.Get(), grid.width, grid.height, DXGI_FORMAT_R32G32_FLOAT, 8, z.data());
    auto motion = Input(d.Get(), grid.width, grid.height, DXGI_FORMAT_R32G32B32A32_FLOAT, 16, mv.data());
    if (mode == L"jitter") {
        JitterCheck(sr, d.Get(), ctx.Get(), depth.Get(), motion.Get(), grid);
        return 0;
    }
    for (int frame = 0; frame < 4; ++frame) {
        std::array<ComPtr<ID3D11ShaderResourceView>, 2> colour;
        std::array<mevr::dlss::Input, 2> inputs{};
        for (int eye = 0; eye < 2; ++eye) {
            UINT strong = 140 + frame * 12;
            UINT rb = eye ? (strong << 16) | 28U : (28U << 16) | strong;
            std::vector<UINT> pixels(n);
            for (UINT k = 0; k < n; ++k)
                pixels[k] = 0xff000000U | rb | (Green(k % grid.width, k / grid.width) << 8);
            colour[eye] = Input(d.Get(), grid.width, grid.height, DXGI_FORMAT_R8G8B8A8_UNORM, 4, pixels.data());
            inputs[eye] = {colour[eye].Get(), depth.Get(), motion.Get(), {}};
            inputs[eye].forwardUv = {eye ? .39f : .61f, .45f};
        }
        auto out = sr.Evaluate(inputs, frame == 0 || frame == 3);
        for (int eye = 0; eye < 2; ++eye)
            Verify(d.Get(), ctx.Get(), out[eye], eye, frame, grid);
    }
    return 0;
} catch (const std::exception &error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
