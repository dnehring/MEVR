// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstdint>
#include <d3d11.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <wrl/client.h>

namespace mevr::host::depth_layer {
// Diagnostic only. Record one bounded input replay per process. Synchronous
// readback affects frame times, so measure performance separately before
// starting the route.
class StereoWalkCapture {
    UINT width = 640, height = 400;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> overview;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> overviewView;
    std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, 2> staging;
    D3D11_BOX crop{};
    std::ofstream frames, pixels;
    ULONGLONG start{}, last{};
    unsigned samples{};
    UINT sourceWidth{}, sourceHeight{};
    bool done{};

  public:
    void Abort() noexcept {
        done = true;
        frames.exceptions(std::ios::goodbit);
        pixels.exceptions(std::ios::goodbit);
        if (frames.is_open()) frames.close();
        if (pixels.is_open()) pixels.close();
        staging = {};
        overviewView.Reset();
        overview.Reset();
    }
    void SessionEnded() noexcept {
        if (samples) Abort();
    }
    void Close() {
        done = true;
        frames.close();
        pixels.close();
        staging = {};
        overviewView.Reset();
        overview.Reset();
    }
    void Sample(ID3D11DeviceContext *ctx, const std::array<ID3D11Texture2D *, 2> &pair,
                const std::filesystem::path &folder, bool replay, std::uint64_t pairId, bool fullView) {
        if (done)
            return;
        if (!replay) {
            if (samples)
                Close();
            return;
        }
        const auto now = GetTickCount64();
        if (samples && now - last < 50)
            return;
        if (!samples) {
            if (!std::filesystem::create_directories(folder))
                throw std::runtime_error("eye capture folder already exists");
            std::ofstream meta(folder / "eyes.csv");
            meta.exceptions(std::ios::badbit | std::ios::failbit);
            meta << "eye,format,sourceWidth,sourceHeight,x,y,width,height,"
                    "bytesPerPixel,regionWidth,regionHeight\n";
            Microsoft::WRL::ComPtr<ID3D11Device> device;
            ctx->GetDevice(&device);
            for (int e = 0; e < 2; ++e) {
                D3D11_TEXTURE2D_DESC d{};
                pair[e]->GetDesc(&d);
                if (fullView && e == 0) {
                    auto pyramid = d;
                    pyramid.MipLevels = 3;
                    pyramid.Usage = D3D11_USAGE_DEFAULT;
                    pyramid.CPUAccessFlags = 0;
                    pyramid.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
                    pyramid.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
                    if (FAILED(device->CreateTexture2D(&pyramid, nullptr, &overview)) ||
                        FAILED(device->CreateShaderResourceView(overview.Get(), nullptr, &overviewView)))
                        throw std::runtime_error("full-eye recording texture creation failed");
                    width = d.Width / 4;
                    height = d.Height / 4;
                }
                if (d.Width < width || d.Height < height || d.Format != DXGI_FORMAT_R8G8B8A8_UNORM)
                    throw std::runtime_error("unexpected SR eye dimensions or format");
                const UINT x = fullView ? 0 : (d.Width - width) / 2, y = fullView ? 0 : (d.Height - height) / 2;
                if (e == 0) {
                    sourceWidth = d.Width;
                    sourceHeight = d.Height;
                }
                crop = {x, y, 0, x + width, y + height, 1};
                meta << e << ',' << d.Format << ',' << d.Width << ',' << d.Height << ',' << x << ',' << y << ','
                     << width << ',' << height << ",4," << (fullView ? d.Width : width) << ','
                     << (fullView ? d.Height : height) << '\n';
                d.Width = width;
                d.Height = height;
                d.Usage = D3D11_USAGE_STAGING;
                d.BindFlags = d.MiscFlags = 0;
                d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                if (FAILED(device->CreateTexture2D(&d, nullptr, &staging[e])))
                    throw std::runtime_error("eye staging failed");
            }
            pixels.open(folder / "eyes.raw", std::ios::binary);
            frames.open(folder / "frames.csv");
            pixels.exceptions(std::ios::badbit | std::ios::failbit);
            frames.exceptions(std::ios::badbit | std::ios::failbit);
            frames << "sample,elapsedMs,renderPair\n";
            start = now;
        }
        if (now - start > 20000 || samples >= 400) {
            Close();
            return;
        }
        for (int e = 0; e < 2; ++e) {
            D3D11_TEXTURE2D_DESC d{};
            pair[e]->GetDesc(&d);
            if (d.Width != sourceWidth || d.Height != sourceHeight || d.Format != DXGI_FORMAT_R8G8B8A8_UNORM)
                throw std::runtime_error("SR eye changed during walking capture");
            if (fullView) {
                ctx->CopySubresourceRegion(overview.Get(), 0, 0, 0, 0, pair[e], 0, nullptr);
                ctx->GenerateMips(overviewView.Get());
                ctx->CopySubresourceRegion(staging[e].Get(), 0, 0, 0, 0, overview.Get(), 2, nullptr);
            } else {
                ctx->CopySubresourceRegion(staging[e].Get(), 0, 0, 0, 0, pair[e], 0, &crop);
            }
        }
        for (auto &texture : staging) {
            D3D11_MAPPED_SUBRESOURCE map{};
            if (FAILED(ctx->Map(texture.Get(), 0, D3D11_MAP_READ, 0, &map)))
                throw std::runtime_error("eye readback failed");
            struct Mapping {
                ID3D11DeviceContext *ctx;
                ID3D11Texture2D *texture;
                ~Mapping() { ctx->Unmap(texture, 0); }
            } mapped{ctx, texture.Get()};
            for (UINT y = 0; y < height; ++y)
                pixels.write(static_cast<const char *>(map.pData) + y * map.RowPitch, width * 4);
        }
        frames << samples++ << ',' << now - start << ',' << pairId << '\n';
        last = now;
    }
};
} // namespace mevr::host::depth_layer
