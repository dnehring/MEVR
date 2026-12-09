// SPDX-License-Identifier: MIT
#include "core/d3d11/AlternateEyeWarp.hpp"
#include "plugin/AlternateEyeExperiment.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
using namespace mevr::d3d11::alternate_eye;

constexpr UINT kWidth = 384, kHeight = 192;
constexpr float kGunZ = 37.5f, kWallZ = 300.0f;
constexpr std::uint32_t kGun = 0xff2828e0u;

void Check(bool condition, char const* message) {
    if (condition) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}

struct Fixture {
    std::vector<std::uint32_t> colour = std::vector<std::uint32_t>(kWidth * kHeight);
    std::vector<float> world = std::vector<float>(kWidth * kHeight, 1.0f - 1.0f / kWallZ);
    std::vector<float> foreground = std::vector<float>(kWidth * kHeight, 1.0f);
};

Fixture Draw(float eye, float gun) {
    Fixture frame;
    for (UINT y = 0; y < kHeight; ++y) {
        const float rayY = 1.0f - 2.0f * (static_cast<float>(y) + 0.5f) / kHeight;
        for (UINT x = 0; x < kWidth; ++x) {
            const float rayX = 2.0f * (static_cast<float>(x) + 0.5f) / kWidth - 1.0f;
            const auto i = y * kWidth + x;
            if (std::abs(eye + rayX * kGunZ - gun) < 3.0f && std::abs(rayY * kGunZ + 7.0f) < 3.0f) {
                frame.colour[i] = kGun;
                frame.foreground[i] = 1.0f - 1.0f / kGunZ;
            } else {
                const int tx = static_cast<int>(std::floor((eye + rayX * kWallZ) / 14.0f));
                const int ty = static_cast<int>(std::floor(rayY * kWallZ / 17.0f));
                const std::uint32_t tone = (tx + ty) % 2 == 0 ? 100u : 180u;
                frame.colour[i] = 0xff000000u | (tone * 0x010101u);
            }
        }
    }
    return frame;
}

Camera At(float eye) {
    Camera camera;
    camera.a = 1.0f;
    camera.b = -1.0f;
    camera.view.tvp = {1,0,0,0, 0,1,0,0, 0,0,1,1, 0,0,-1,0};
    camera.view.preViewTranslation[0] = -eye;
    return camera;
}

// Mode 5 (research/78 "A moving head"): the clipped pass's camera with the full depth terms is the full camera, and the
// eye of a render follows from where the two cameras of a frame sit.
void CheckMovingCameras() {
    Camera const full = At(3.125f);
    Camera const clipped = WithDepthTerms(full, 1.0080645f, -1.0080645f);  // a far plane at 125 units
    Check(clipped.view.tvp != full.view.tvp && clipped.a != full.a, "the clipped camera kept the full depth terms");
    Camera const back = WithDepthTerms(clipped, full.a, full.b);
    Check(back.view.tvp == full.view.tvp && back.a == full.a && back.b == full.b,
          "the full depth terms did not give the full camera back");
    Check(EyeOf(At(3.125f), At(-3.125f)) == 1, "the right eye's render was not found right");
    Check(EyeOf(At(-3.125f), At(3.125f)) == 0, "the left eye's render was not found left");
    Check(EyeOf(At(1.0f), At(1.5f)) == -1, "two cameras half a unit apart were taken for two eyes");
}

ComPtr<ID3D11Texture2D> Upload(ID3D11Device* device, DXGI_FORMAT format, void const* pixels) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = kWidth;
    desc.Height = kHeight;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = format;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels, kWidth * 4, 0};
    ComPtr<ID3D11Texture2D> result;
    Check(SUCCEEDED(device->CreateTexture2D(&desc, &data, &result)), "upload failed");
    return result;
}

ComPtr<ID3D11ShaderResourceView> View(ID3D11Device* device, ID3D11Texture2D* texture) {
    ComPtr<ID3D11ShaderResourceView> result;
    Check(SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, &result)), "create SRV failed");
    return result;
}

std::vector<std::uint32_t> Read(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* texture) {
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    desc.BindFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "create staging failed");
    context->CopyResource(staging.Get(), texture);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "readback failed");
    std::vector<std::uint32_t> output(kWidth * kHeight);
    auto const* bytes = static_cast<unsigned char const*>(mapped.pData);
    for (UINT y = 0; y < kHeight; ++y)
        std::memcpy(output.data() + y * kWidth, bytes + y * mapped.RowPitch, kWidth * sizeof(output[0]));
    context->Unmap(staging.Get(), 0);
    return output;
}
// Translate both cameras by two wall pixels between captures. Only history can supply the wall behind the source gun.
void CheckMovingHistory(ID3D11Device* device, ID3D11DeviceContext* context) {
    constexpr float previousLeft = -3.125f, previousRight = 3.125f;
    constexpr float currentLeft = 0.0f, currentRight = 6.25f;
    auto const reference = Draw(currentRight, 0.0f);
    auto run = [&](Warp& warp, float source, float destination, int eye, bool contiguous, bool corrected) {
        auto const frame = Draw(source, 0.0f);
        auto const colour = Upload(device, DXGI_FORMAT_R8G8B8A8_UNORM, frame.colour.data());
        auto const world = View(device, Upload(device, DXGI_FORMAT_R32_FLOAT, frame.world.data()).Get());
        auto const foreground = View(device, Upload(device, DXGI_FORMAT_R32_FLOAT, frame.foreground.data()).Get());
        auto* output = warp.Run(context, colour.Get(), {world.Get(), foreground.Get(), 1.0f},
                                At(source), At(destination), eye, contiguous, nullptr, corrected);
        Check(output != nullptr, "moving history warp failed");
        return Read(device, context, output);
    };
    Warp samePixel;
    Warp corrected;
    run(samePixel, previousRight, previousLeft, 1, false, false);
    run(corrected, previousRight, previousLeft, 1, false, true);
    auto const old = run(samePixel, currentLeft, currentRight, 0, true, false);
    auto const candidate = run(corrected, currentLeft, currentRight, 0, true, true);
    const auto error = [&](std::vector<std::uint32_t> const& pixels) {
        unsigned wrong = 0;
        for (UINT y = 8; y < kHeight - 8; ++y) {
            for (UINT x = kWidth / 2 - 64; x < kWidth / 2 + 64; ++x) {
                const auto i = y * kWidth + x;
                wrong += pixels[i] != reference.colour[i] ? 1u : 0u;
            }
        }
        return wrong;
    };
    const unsigned before = error(old), after = error(candidate);
    std::printf("moving history mismatches %u -> %u\n", before, after);
    Check(after < before, "camera-corrected history must improve the newly exposed static wall");

    corrected.ResetHistory();
    Warp empty;
    Check(run(corrected, currentLeft, currentRight, 0, true, true) ==
          run(empty, currentLeft, currentRight, 0, false, true), "a reset must discard the opposite eye's history");
}

} // namespace

int main() {
    using namespace mevr::host::alternate_eye;
    const HorizontalWindow eyeFov{-1.31f, 0.89f};
    const auto wider = AdjustHorizontalWindow(eyeFov, 128.0f / 2500.0f);
    const auto aperture = AdjustHorizontalWindow(wider, -128.0f / 2756.0f);
    Check(wider.left < eyeFov.left && wider.right > eyeFov.right, "guard added no horizontal coverage");
    Check(std::abs(aperture.left - eyeFov.left) < 0.00001f && std::abs(aperture.right - eyeFov.right) < 0.00001f,
          "cropping the guard must restore the original asymmetric frustum");
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    Check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                     D3D11_SDK_VERSION, &device, nullptr, &context)), "D3D11 WARP unavailable");
    Warp warp;
    Warp hybrid;
    CheckMovingCameras();
    CheckMovingHistory(device.Get(), context.Get());
    constexpr std::array<float, 2> eyes{-3.125f, 3.125f};
    for (int step = 0; step < 4; ++step) {
        const int eye = step % 2;
        const float gun = step < 2 ? -9.0f + static_cast<float>(step) * 18.0f : 10.0f - static_cast<float>(step) * 8.0f;
        auto const actual = Draw(eyes[eye], gun);
        auto const reference = Draw(eyes[1 - eye], gun);
        auto const colour = Upload(device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, actual.colour.data());
        auto const world = Upload(device.Get(), DXGI_FORMAT_R32_FLOAT, actual.world.data());
        auto const foreground = Upload(device.Get(), DXGI_FORMAT_R32_FLOAT, actual.foreground.data());
        auto const worldRead = View(device.Get(), world.Get());
        auto const foregroundRead = View(device.Get(), foreground.Get());
        auto* image = warp.Run(context.Get(), colour.Get(), {worldRead.Get(), foregroundRead.Get(), 1.0f},
                               At(eyes[eye]), At(eyes[1 - eye]), eye, step > 0);
        Check(image != nullptr, "warp failed");
        auto const observed = Read(device.Get(), context.Get(), image);
        unsigned missingGun = 0, falseGun = 0, trueGun = 0, backgroundError = 0;
        for (UINT y = 4; y < kHeight - 4; ++y) {
            for (UINT x = 8; x < kWidth - 8; ++x) {
                const auto i = y * kWidth + x;
                const bool wantsGun = reference.colour[i] == kGun;
                const bool showsGun = observed[i] == kGun;
                trueGun += wantsGun ? 1u : 0u;
                missingGun += wantsGun && !showsGun ? 1u : 0u;
                falseGun += !wantsGun && showsGun ? 1u : 0u;
                backgroundError += !wantsGun && observed[i] != reference.colour[i] ? 1u : 0u;
            }
        }
        std::printf("sweep %d, real eye %d, gun %u, missing %u, extra %u, background mismatches %u\n",
                    step, eye, trueGun, missingGun, falseGun, backgroundError);
        Check(trueGun > 400 && missingGun < trueGun / 10, "missed the current foreground");
        Check(falseGun < trueGun / 10, "left a second gun silhouette");
        Check(backgroundError < kWidth * kHeight / 20, "misprojected the static background");

        // A distinct native colour proves the result used the other camera's gun, even where the source
        // cannot see it. The near camera's depth is clear everywhere outside the gun.
        constexpr std::uint32_t nativeGun = 0xff20d090u;
        std::vector<std::uint32_t> nearColour(kWidth * kHeight);
        std::vector<float> nearDepth(kWidth * kHeight, 1.0f);
        for (std::size_t i = 0; i < nearColour.size(); ++i) {
            if (reference.colour[i] == kGun) {
                nearColour[i] = nativeGun;
                nearDepth[i] = (1.0f - 1.0f / kGunZ) * 125.0f / 124.0f;
            }
        }
        auto const native = Upload(device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, nearColour.data());
        auto const nativeDepth = Upload(device.Get(), DXGI_FORMAT_R32_FLOAT, nearDepth.data());
        auto const nativeRead = View(device.Get(), nativeDepth.Get());
        NearLayer nearLayer{native.Get(), {nativeRead.Get(), nativeRead.Get(), 1.0f}, 125.0f};
        auto* mixed = hybrid.Run(context.Get(), colour.Get(), {worldRead.Get(), foregroundRead.Get(), 1.0f},
                                 At(eyes[eye]), At(eyes[1 - eye]), eye, step > 0, &nearLayer);
        Check(mixed != nullptr, "hybrid warp failed");
        auto const mixedPixels = Read(device.Get(), context.Get(), mixed);
        for (std::size_t i = 0; i < mixedPixels.size(); ++i) {
            Check(mixedPixels[i] != kGun, "hybrid warp brought the source gun into the background");
            Check((mixedPixels[i] == nativeGun) == (reference.colour[i] == kGun), "native gun mask differed from rendered stereo");
        }
    }
}
