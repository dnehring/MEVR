// SPDX-License-Identifier: MIT
// Reproject LE1's same-eye depth snapshots on software D3D11. See research/116.
#include "core/vr/MotionCapture.hpp"
#include "core/vr/CameraMotionShader.hpp"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

void CheckTemporalGuides();

namespace {
namespace mc = mevr::vr::motion_capture;
namespace sm = mevr::vr::screen_matrix;
using Microsoft::WRL::ComPtr;
using Pixel = std::array<float, 4>;
struct Capture {
    mc::Header header;
    std::vector<float> planes;
};
void Require(bool ok, char const *message) {
    if (!ok)
        throw std::runtime_error(message);
}
void Check(HRESULT hr, char const *message) {
    if (FAILED(hr)) {
        std::fprintf(stderr, "%s (HRESULT 0x%08lx)\n", message, static_cast<unsigned long>(hr));
        throw std::runtime_error(message);
    }
}
Capture Load(char const *path) {
    Capture capture;
    auto &h = capture.header;
    std::ifstream in(path, std::ios::binary);
    Require(static_cast<bool>(in.read(reinterpret_cast<char *>(&h), sizeof(h))), "cannot read capture header");
    auto const n = static_cast<std::uint64_t>(h.width) * h.height;
    Require(h.magic == mc::Header{}.magic && h.eye < 2 && n > 0 && n <= 32 * 1024 * 1024 && h.width <= 16384 &&
                h.height <= 16384,
            "invalid or oversized motion capture");
    auto const bytes = n * 2 * sizeof(float);
    Require(std::filesystem::file_size(path) == sizeof(h) + bytes, "capture file length does not match the grid");
    capture.planes.resize(static_cast<size_t>(n * 2));
    Require(static_cast<bool>(
                in.read(reinterpret_cast<char *>(capture.planes.data()), static_cast<std::streamsize>(bytes))),
            "cannot read capture pixels");
    Require(std::all_of(capture.planes.begin(), capture.planes.end(), [](float v) { return v >= 0 && v <= 1; }),
            "capture contains invalid depth or luma");
    return capture;
}
void ValidatePair(mc::Header const &a, mc::Header const &b) {
    Require(a.eye == b.eye && a.process == b.process && a.epoch == b.epoch, "eye or capture epoch differs");
    Require(a.frame < b.frame, "expected previous capture first and a newer frame second");
    Require(a.width == b.width && a.height == b.height, "render grid changed");
}
struct Probe {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ComputeShader> shader;
    Probe() {
        Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                                nullptr, &context),
              "create WARP device");
        ComPtr<ID3DBlob> code, errors;
        auto hr = D3DCompile(mc::kCameraMotionShader, sizeof(mc::kCameraMotionShader) - 1, "camera motion", nullptr,
                             nullptr, "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
        if (errors)
            std::fprintf(stderr, "%s\n", static_cast<char const *>(errors->GetBufferPointer()));
        Check(hr, "compile motion shader");
        Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader),
              "create shader");
    }
    ComPtr<ID3D11Buffer> Buffer(UINT bytes, UINT bind, UINT stride, void const *data) {
        D3D11_BUFFER_DESC d{};
        d.ByteWidth = bytes;
        d.BindFlags = bind;
        d.Usage = bind ? D3D11_USAGE_DEFAULT : D3D11_USAGE_STAGING;
        d.CPUAccessFlags = bind ? 0u : D3D11_CPU_ACCESS_READ;
        d.StructureByteStride = stride;
        d.MiscFlags = stride ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : 0u;
        D3D11_SUBRESOURCE_DATA initial{data, 0, 0};
        ComPtr<ID3D11Buffer> b;
        Check(device->CreateBuffer(&d, data ? &initial : nullptr, &b), "create probe buffer");
        return b;
    }
    ComPtr<ID3D11ShaderResourceView> Input(Capture const &image) {
        auto buffer = Buffer(static_cast<UINT>(image.planes.size() * sizeof(float)), D3D11_BIND_SHADER_RESOURCE,
                             sizeof(float), image.planes.data());
        ComPtr<ID3D11ShaderResourceView> srv;
        Check(device->CreateShaderResourceView(buffer.Get(), nullptr, &srv), "create input view");
        return srv;
    }
    std::vector<Pixel> Run(Capture const &previous, Capture const &current) {
        auto const &a = previous.header;
        auto const &b = current.header;
        ValidatePair(a, b);
        auto matrix = sm::ClipToPrevious(b.view.tvp, b.view.preViewTranslation, a.view.tvp, a.view.preViewTranslation);
        auto clip = sm::ScreenToClip(a.view.tvp);
        Require(matrix && clip && sm::ScreenToClip(b.view.tvp), "invalid perspective transforms");
        struct Constants {
            sm::Mat4 m;
            UINT width, height;
            float infinityZ;
            UINT pad;
        };
        static_assert(sizeof(Constants) == 80);
        Constants constants{*matrix, b.width, b.height, (*clip)[10], 0};
        UINT const pixels = b.width * b.height;
        UINT const bytes = pixels * static_cast<UINT>(sizeof(Pixel));
        auto cb = Buffer(sizeof(constants), D3D11_BIND_CONSTANT_BUFFER, 0, &constants);
        auto now = Input(current), before = Input(previous);
        auto output = Buffer(bytes, D3D11_BIND_UNORDERED_ACCESS, sizeof(Pixel), nullptr);
        ComPtr<ID3D11UnorderedAccessView> uav;
        Check(device->CreateUnorderedAccessView(output.Get(), nullptr, &uav), "create output view");
        auto readback = Buffer(bytes, 0, 0, nullptr);
        ID3D11ShaderResourceView *inputs[]{now.Get(), before.Get()};
        context->CSSetShader(shader.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, cb.GetAddressOf());
        context->CSSetShaderResources(0, 2, inputs);
        context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
        context->Dispatch((b.width + 7) / 8, (b.height + 7) / 8, 1);
        context->ClearState(); // dedicated software device
        context->CopyResource(readback.Get(), output.Get());
        std::vector<Pixel> result(pixels);
        D3D11_MAPPED_SUBRESOURCE map{};
        Check(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &map), "read motion output");
        std::memcpy(result.data(), map.pData, bytes);
        context->Unmap(readback.Get(), 0);
        return result;
    }
};

void SelfTest(Probe &probe) {
    // 100 units/m, 2 m wall, 80-pixel eye and 90-degree horizontal FOV: a 10 cm lean moves history 2 pixels.
    constexpr UINT w = 80, h = 48, n = w * h;
    Capture a;
    a.header.width = w;
    a.header.height = h;
    a.header.view.tvp = {1, 0, 0, 0, 0, 1, 0, 0, -.14f, .07f, .999f, 1, 0, 0, -9.99f, 0};
    a.header.view.preViewTranslation = {-30000, -60000, -100};
    a.planes.resize(2 * n);
    auto texture = [](UINT x, UINT y) { return static_cast<float>((x * 13 + y * 7) % 79) / 79; };
    for (UINT i = 0; i < n; ++i) {
        a.planes[i] = .999f - 9.99f / 200;
        a.planes[n + i] = texture(i % w, i / w);
    }
    auto b = a;
    b.header.frame = 1;
    b.header.view.preViewTranslation[0] -= 10;
    for (UINT i = 0; i < n; ++i)
        b.planes[n + i] = texture(i % w + 2, i / w);
    constexpr UINT centre = 24 * w + 40;
    auto result = probe.Run(a, b);
    auto p = result[centre];
    Require(std::abs(p[0] - 2) < .001f && std::abs(p[1]) < .001f && p[2] >= 0 && p[2] < .001f && p[3] > .1f,
            "10 cm lean failed to align the static wall");
    Require(result[centre + w / 2 - 1][2] < 0, "out-of-view history accepted");
    std::printf("10 cm lean at 2 m: (%g, %g) px, luma error %.5f -> %.5f\n", p[0], p[1], p[3], p[2]);
    b.header.view = a.header.view;
    b.planes = a.planes;
    // A coplanar patterned panel slides laterally in front of a fixed camera. Its depth cannot explain the motion.
    for (UINT y = 18; y < 30; ++y) {
        for (UINT x = 32; x < 48; ++x)
            b.planes[n + y * w + x] = texture(x + 2, y);
    }
    p = probe.Run(a, b)[centre];
    Require(std::abs(p[0]) < .001f && std::abs(p[1]) < .001f && p[2] > .1f && std::abs(p[2] - p[3]) < .001f,
            "camera vectors unexpectedly explained independent foreground motion");
    std::printf("stationary camera, changed foreground: (%g, %g) px, residual %.5f\n", p[0], p[1], p[2]);
    b.header.view.preViewTranslation[1] -= 10;
    p = probe.Run(a, b)[centre];
    Require(std::abs(p[1] + 1.2f) < .001f, "vertical vector has wrong scale or sign");
    b.planes[centre] = .999f;
    p = probe.Run(a, b)[centre];
    Require(std::abs(p[1]) < .001f && p[2] < 0, "sky translated or mismatched depth accepted");
    // Rotate the previous camera by one degree about its vertical axis. Check a ray at the actual
    // off-centre projection's centre pixel against the tangent addition formula, including the sky.
    constexpr float yaw = .01745329252f;
    float const cs = std::cos(yaw), sn = std::sin(yaw);
    sm::Mat4 rotation{cs, 0, -sn, 0, 0, 1, 0, 0, sn, 0, cs, 0, 0, 0, 0, 1};
    a.header.view.tvp = sm::Multiply(rotation, b.header.view.tvp);
    a.header.view.preViewTranslation = b.header.view.preViewTranslation;
    a.planes.assign(2 * n, .999f);
    float const rayX = (40.5f / w * 2 - 1) + .14f;
    float const wantX = (std::tan(std::atan(rayX) + yaw) - rayX) * w / 2;
    p = probe.Run(a, b)[centre];
    Require(std::abs(p[0] - wantX) < .001f && p[2] >= 0, "sky rotation does not follow the off-centre ray");
    std::printf("one-degree yaw at sky: %.4f px, analytic %.4f px\n", p[0], wantX);
    b.header.eye = 1;
    bool rejected = false;
    try {
        ValidatePair(a.header, b.header);
    } catch (std::runtime_error const &) {
        rejected = true;
    }
    Require(rejected, "cross-eye history accepted");
}

unsigned Coordinate(char const *s) {
    unsigned value = 0;
    auto const end = s + std::strlen(s);
    auto const parsed = std::from_chars(s, end, value);
    Require(parsed.ec == std::errc{} && parsed.ptr == end, "expected an unsigned pixel coordinate");
    return value;
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--check") {
            Probe probe;
            SelfTest(probe);
            CheckTemporalGuides();
            return 0;
        }
        Require(argc == 3 || argc == 7,
                "usage: mevr-motion-probe PREVIOUS.mevrmotion CURRENT.mevrmotion [x y width height] | --check");
        auto previous = Load(argv[1]), current = Load(argv[2]);
        auto const &h = current.header;
        unsigned x = 0, y = 0, width = h.width, height = h.height;
        if (argc == 7) {
            x = Coordinate(argv[3]);
            y = Coordinate(argv[4]);
            width = Coordinate(argv[5]);
            height = Coordinate(argv[6]);
            Require(x < h.width && y < h.height && width && height && width <= h.width - x && height <= h.height - y,
                    "ROI outside image");
        }
        Probe probe;
        auto result = probe.Run(previous, current);
        std::uint64_t valid = 0;
        double warped = 0, identity = 0, allPixelsIdentity = 0, dx = 0, dy = 0;
        auto const lumaOffset = static_cast<std::size_t>(h.width) * h.height;
        for (unsigned row = y; row < y + height; ++row) {
            for (unsigned col = x; col < x + width; ++col) {
                auto const index = static_cast<std::size_t>(row) * h.width + col;
                auto const &p = result[index];
                allPixelsIdentity += std::abs(current.planes[lumaOffset + index] - previous.planes[lumaOffset + index]);
                if (p[2] < 0)
                    continue;
                warped += p[2];
                identity += p[3];
                dx += p[0];
                dy += p[1];
                ++valid;
            }
        }
        std::printf("%s eye; %llu submitted-frame interval; %llu/%u depth-consistent pixels\n",
                    h.eye ? "right" : "left", static_cast<unsigned long long>(h.frame - previous.header.frame),
                    static_cast<unsigned long long>(valid), width * height);
        std::printf("fixed-pixel luma error over all pixels (0..255, before depth rejection): %.3f\n",
                    allPixelsIdentity * 255 / (width * height));
        Require(valid > 0, "no comparable pixels");
        std::printf("mean displacement to previous image (source pixels): dx %+.3f, dy %+.3f\n", dx / valid, dy / valid);
        std::printf("mean absolute luma error (0..255): fixed pixels %.3f, camera-reprojected %.3f\n",
                    identity * 255 / valid, warped * 255 / valid);
        return 0;
    } catch (std::exception const &e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
