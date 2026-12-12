// SPDX-License-Identifier: MIT
#include "core/d3d11/AlternateEyeWarp.hpp"
#include "plugin/AlternateEyeExperiment.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <DirectXPackedVector.h>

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

// research/78 "Effects that write no depth": a glow beside the gun, at the gun's depth, that writes no depth (as translucency
// doesn't). The full eye carries it at the wall's depth, so the plain warp lays it flat on the wall beside its true place; the
// near render, started black, carries it alone. With the effects on, the warped eye shows it where its own render does and
// no copy at the wall's depth (the full eye's glow is kept out of the warp by its last near render's tiles).
constexpr std::uint32_t kGlow = 0xff00c800u;   // green, laid on by screen
constexpr std::uint32_t kNativeGun = 0xffd02090u;   // purple: never taken for the glow
// The near render's "black" as ME2 draws it: a dark blue sky and fog, about 0.03 linear but 0.19 as the 8-bit code the warp
// reads (the first game run counted it as an effect everywhere, with the floor taken as a code).
constexpr std::uint32_t kNearBackground = 0xff302418u;

bool OnGlow(float eye, float gun, float rayX, float rayY) {
    const float x = eye + rayX * kGunZ - gun;
    return x > -8.0f && x < -5.0f && std::abs(rayY * kGunZ + 7.0f) < 3.0f;   // left of the gun: its copy shows, not behind it
}
std::uint32_t Screen(std::uint32_t base, std::uint32_t glow) {
    std::uint32_t out = 0xff000000u;
    for (int shift = 0; shift < 24; shift += 8) {
        const unsigned b = (base >> shift) & 0xffu, g = (glow >> shift) & 0xffu;
        out |= std::min(255u, b + (g * (255u - b) + 127u) / 255u) << shift;
    }
    return out;
}
bool IsGlow(std::uint32_t pixel) {
    const int r = static_cast<int>(pixel & 0xffu), g = static_cast<int>((pixel >> 8) & 0xffu),
              b = static_cast<int>((pixel >> 16) & 0xffu);
    return g > std::max(r, b) + 40;
}
template <typename Visit> void Rays(Visit visit) {
    for (UINT y = 0; y < kHeight; ++y) {
        const float rayY = 1.0f - 2.0f * (static_cast<float>(y) + 0.5f) / kHeight;
        for (UINT x = 0; x < kWidth; ++x) visit(y * kWidth + x, 2.0f * (static_cast<float>(x) + 0.5f) / kWidth - 1.0f, rayY);
    }
}
Fixture DrawWithGlow(float eye, float gun) {
    Fixture frame = Draw(eye, gun);
    Rays([&](UINT i, float rayX, float rayY) {
        if (frame.colour[i] != kGun && OnGlow(eye, gun, rayX, rayY)) frame.colour[i] = Screen(frame.colour[i], kGlow);
    });
    return frame;
}
// The near render started black: its gun with its depth, its glow over the game's near-black with none.
Fixture NearWithGlow(float eye, float gun) {
    Fixture const full = Draw(eye, gun);
    Fixture frame;
    std::fill(frame.colour.begin(), frame.colour.end(), kNearBackground);
    std::fill(frame.world.begin(), frame.world.end(), 1.0f);
    Rays([&](UINT i, float rayX, float rayY) {
        if (full.colour[i] == kGun) {
            frame.colour[i] = kNativeGun;
            frame.world[i] = (1.0f - 1.0f / kGunZ) * 125.0f / 124.0f;
        } else if (OnGlow(eye, gun, rayX, rayY)) {
            frame.colour[i] = kGlow;
        }
    });
    return frame;
}

void CheckEffects(ID3D11Device* device, ID3D11DeviceContext* context) {
    constexpr float left = -3.125f, right = 3.125f, gun = 0.0f;
    auto run = [&](Warp& warp, float source, float destination, int eye, bool contiguous, bool effects) {
        auto const frame = DrawWithGlow(source, gun);
        auto const colour = Upload(device, DXGI_FORMAT_R8G8B8A8_UNORM, frame.colour.data());
        auto const world = View(device, Upload(device, DXGI_FORMAT_R32_FLOAT, frame.world.data()).Get());
        auto const foreground = View(device, Upload(device, DXGI_FORMAT_R32_FLOAT, frame.foreground.data()).Get());
        auto const nearFrame = NearWithGlow(destination, gun);
        auto const nearColour = Upload(device, DXGI_FORMAT_R8G8B8A8_UNORM, nearFrame.colour.data());
        auto const nearDepth = View(device, Upload(device, DXGI_FORMAT_R32_FLOAT, nearFrame.world.data()).Get());
        NearLayer layer{nearColour.Get(), {nearDepth.Get(), nearDepth.Get(), 1.0f}, 125.0f};
        layer.effects = effects;
        auto* output = warp.Run(context, colour.Get(), {world.Get(), foreground.Get(), 1.0f}, At(source), At(destination),
                                eye, contiguous, &layer);
        Check(output != nullptr, "effects warp failed");
        return Read(device, context, output);
    };
    Warp withEffects, plain;
    // The right eye warped, with no history: its glow can only come from its own near render, laid over the warped wall.
    auto const first = run(withEffects, left, right, 0, false, true);   // and its near render's glow is remembered
    auto const firstPlain = run(plain, left, right, 0, false, false);
    auto const fixed = run(withEffects, right, left, 1, true, true);   // the right eye full, warped into the left
    auto const flat = run(plain, right, left, 1, true, false);
    Fixture reference = DrawWithGlow(right, gun);
    auto count = [&](std::vector<std::uint32_t> const& pixels, unsigned& ghost, unsigned& glow, unsigned& wanted) {
        ghost = glow = wanted = 0;
        for (UINT y = 4; y < kHeight - 4; ++y) {
            for (UINT x = 8; x < kWidth - 8; ++x) {
                const auto i = y * kWidth + x;
                const bool wants = IsGlow(reference.colour[i]), shows = IsGlow(pixels[i]);
                wanted += wants ? 1u : 0u;
                glow += wants && shows ? 1u : 0u;
                ghost += !wants && shows ? 1u : 0u;
            }
        }
    };
    unsigned ghostFlat, glowFlat, wanted, ghostFixed, glowFixed;
    count(firstPlain, ghostFlat, glowFlat, wanted);
    count(first, ghostFixed, glowFixed, wanted);
    std::printf("effects, no history: glow %u, plain warp shows %u, with effects %u\n", wanted, glowFlat, glowFixed);
    Check(glowFlat < wanted / 10, "the plain warp put the glow in its place by itself (the test proves nothing)");
    Check(glowFixed > wanted * 9 / 10, "the near render's glow was not laid over the warped eye");
    unsigned washed = 0;   // the near render's dark background laid over the warped wall
    for (std::size_t i = 0; i < first.size(); ++i) washed += first[i] != firstPlain[i] && !IsGlow(first[i]) ? 1u : 0u;
    std::printf("effects: background pixels changed by the near render %u\n", washed);
    Check(washed < first.size() / 50, "the near render's dark background was laid over the warped eye as an effect");
    reference = DrawWithGlow(left, gun);
    count(flat, ghostFlat, glowFlat, wanted);
    count(fixed, ghostFixed, glowFixed, wanted);
    std::printf("effects: glow %u, plain warp shows %u and %u beside it, with effects %u and %u beside it\n", wanted, glowFlat,
                ghostFlat, glowFixed, ghostFixed);
    Check(wanted > 100 && ghostFlat > wanted / 2, "the plain warp did not lay the test's glow flat (the test proves nothing)");
    Check(ghostFixed < wanted / 20, "the full eye's glow was warped flat onto the background");
    Check(glowFixed > wanted * 9 / 10, "the warped eye lost its glow");

    // The mask stays round the glow: the debug view's orange (history taken for an effect) covers its tiles, not the eye.
    Warp tinted;
    tinted.SetDebugView(true);
    run(tinted, left, right, 0, false, true);
    auto const tags = run(tinted, right, left, 1, true, true);
    unsigned orange = 0;
    for (std::uint32_t const pixel : tags) {
        const int r = static_cast<int>(pixel & 0xffu), g = static_cast<int>((pixel >> 8) & 0xffu),
                  b = static_cast<int>((pixel >> 16) & 0xffu);
        orange += r > g + 40 && g > b + 40 ? 1u : 0u;
    }
    std::printf("effects: pixels taken from history for an effect %u of %zu\n", orange, tags.size());
    Check(orange > 0, "no pixel was kept out of the warp for the full eye's glow");
    Check(orange < tags.size() / 10, "the effect mask covered the eye, not the glow");
}

void CheckHdrOpaqueWarp(ID3D11Device* device, ID3D11DeviceContext* context) {
    // 1. CPU depth-conversion helper precision check (LE2 observed projection terms).
    constexpr float fullA = 0.999f, fullB = -9.99f;
    constexpr float nearA = 125.0f / 115.0f, nearB = -10.0f * nearA;
    for (float dist : {15.0f, 37.5f, 80.0f, 110.0f}) {
        float const nearDev = nearA + nearB / dist;
        float const fullDev = ConvertNearToFullDeviceDepth(nearDev, nearA, nearB, fullA, fullB);
        float const recovered = fullB / (fullDev - fullA);
        Check(std::abs(recovered - dist) < 0.01f, "near-to-full device depth conversion lost accuracy");
    }

    // 2. Real D3D11 GPU check: R16G16B16A16_FLOAT HDR SceneColor + R24G8_TYPELESS SceneDepth with stencil = 0x5A.
    D3D11_TEXTURE2D_DESC cDesc{};
    cDesc.Width = kWidth;
    cDesc.Height = kHeight;
    cDesc.MipLevels = cDesc.ArraySize = cDesc.SampleDesc.Count = 1;
    cDesc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    cDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    D3D11_TEXTURE2D_DESC dDesc = cDesc;
    dDesc.Format = DXGI_FORMAT_R24G8_TYPELESS;
    dDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;

    auto makeColor = [&](float r, float g, float b, float a) {
        std::vector<DirectX::PackedVector::HALF> data(kWidth * kHeight * 4);
        auto const hr = DirectX::PackedVector::XMConvertFloatToHalf(r);
        auto const hg = DirectX::PackedVector::XMConvertFloatToHalf(g);
        auto const hb = DirectX::PackedVector::XMConvertFloatToHalf(b);
        auto const ha = DirectX::PackedVector::XMConvertFloatToHalf(a);
        for (std::size_t i = 0; i < kWidth * kHeight; ++i) {
            data[i * 4 + 0] = hr; data[i * 4 + 1] = hg; data[i * 4 + 2] = hb; data[i * 4 + 3] = ha;
        }
        D3D11_SUBRESOURCE_DATA init{data.data(), kWidth * 8, 0};
        ComPtr<ID3D11Texture2D> tex;
        Check(SUCCEEDED(device->CreateTexture2D(&cDesc, &init, &tex)), "create HDR color failed");
        return tex;
    };
    auto makeDepthStencil = [&](float depthVal, std::uint8_t stencilVal) {
        std::uint32_t const d24 = static_cast<std::uint32_t>(std::clamp(depthVal, 0.0f, 1.0f) * 16777215.0f + 0.5f) & 0x00FFFFFFu;
        std::uint32_t const packed = d24 | (static_cast<std::uint32_t>(stencilVal) << 24);
        std::vector<std::uint32_t> data(kWidth * kHeight, packed);
        D3D11_SUBRESOURCE_DATA init{data.data(), kWidth * 4, 0};
        ComPtr<ID3D11Texture2D> tex;
        Check(SUCCEEDED(device->CreateTexture2D(&dDesc, &init, &tex)), "create R24G8 depth failed");
        return tex;
    };

    // Pass 0: bright HDR opaque wall (R=2.5, G=0.5, B=0.25, A=0.75) at 300 UU.
    float const wallFullDepth = fullA + fullB / kWallZ;
    auto pass0Color = makeColor(2.5f, 0.5f, 0.25f, 0.75f);
    auto pass0Depth = makeDepthStencil(wallFullDepth, 0x00);

    // Pass 1: native near gun on left half (x < kWidth/2) at 50 UU (R=0.2, G=3.0, B=0.4, A=0.9), clear on right half;
    // stencil = 0x5A everywhere to prove ResolveHdrAndDepthPS preserves the 8-bit stencil plane.
    float const gunNearDepth = nearA + nearB / 50.0f;
    float const gunFullDepth = fullA + fullB / 50.0f;
    std::vector<DirectX::PackedVector::HALF> p1ColorData(kWidth * kHeight * 4);
    std::vector<std::uint32_t> p1DepthData(kWidth * kHeight);
    std::uint32_t const nearD24 = static_cast<std::uint32_t>(gunNearDepth * 16777215.0f + 0.5f) & 0x00FFFFFFu;
    std::uint32_t const clearD24 = 0x00FFFFFFu;
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < kWidth; ++x) {
            std::size_t const i = y * kWidth + x;
            bool const nearHalf = x < kWidth / 2;
            p1ColorData[i * 4 + 0] = DirectX::PackedVector::XMConvertFloatToHalf(nearHalf ? 0.2f : 0.0f);
            p1ColorData[i * 4 + 1] = DirectX::PackedVector::XMConvertFloatToHalf(nearHalf ? 3.0f : 0.0f);
            p1ColorData[i * 4 + 2] = DirectX::PackedVector::XMConvertFloatToHalf(nearHalf ? 0.4f : 0.0f);
            p1ColorData[i * 4 + 3] = DirectX::PackedVector::XMConvertFloatToHalf(nearHalf ? 0.9f : 0.0f);
            p1DepthData[i] = (nearHalf ? nearD24 : clearD24) | (0x5Au << 24);
        }
    }
    D3D11_SUBRESOURCE_DATA p1cInit{p1ColorData.data(), kWidth * 8, 0};
    D3D11_SUBRESOURCE_DATA p1dInit{p1DepthData.data(), kWidth * 4, 0};
    ComPtr<ID3D11Texture2D> pass1Color, pass1Depth;
    Check(SUCCEEDED(device->CreateTexture2D(&cDesc, &p1cInit, &pass1Color)), "create pass1 HDR color failed");
    Check(SUCCEEDED(device->CreateTexture2D(&dDesc, &p1dInit, &pass1Depth)), "create pass1 R24G8 depth failed");

    Camera cam0 = WithDepthTerms(At(-3.125f), fullA, fullB);
    Camera cam1 = WithDepthTerms(At(+3.125f), fullA, fullB);
    HdrOpaqueWarp hdrWarp;
    Check(hdrWarp.CapturePass0(context, pass0Color.Get(), pass0Depth.Get(), kWidth, kHeight), "CapturePass0 failed");
    char const* fail = nullptr;
    Check(hdrWarp.InjectPass1(context, pass1Color.Get(), pass1Depth.Get(), cam0, cam1, 125.0f, nearA, nearB,
                              0, false, false, 0, 0, kWidth, kHeight, &fail), "InjectPass1 failed");

    // Read back HDR color and R24G8 depth+stencil.
    D3D11_TEXTURE2D_DESC cStageDesc = cDesc;
    cStageDesc.BindFlags = 0; cStageDesc.Usage = D3D11_USAGE_STAGING; cStageDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    D3D11_TEXTURE2D_DESC dStageDesc = dDesc;
    dStageDesc.BindFlags = 0; dStageDesc.Usage = D3D11_USAGE_STAGING; dStageDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> cStage, dStage;
    Check(SUCCEEDED(device->CreateTexture2D(&cStageDesc, nullptr, &cStage)), "create HDR staging failed");
    Check(SUCCEEDED(device->CreateTexture2D(&dStageDesc, nullptr, &dStage)), "create depth staging failed");
    context->CopyResource(cStage.Get(), pass1Color.Get());
    context->CopyResource(dStage.Get(), pass1Depth.Get());

    D3D11_MAPPED_SUBRESOURCE cm{}, dm{};
    Check(SUCCEEDED(context->Map(cStage.Get(), 0, D3D11_MAP_READ, 0, &cm)), "map HDR color failed");
    Check(SUCCEEDED(context->Map(dStage.Get(), 0, D3D11_MAP_READ, 0, &dm)), "map R24G8 depth failed");

    auto readHalf4 = [&](UINT x, UINT y, float out[4]) {
        auto const* row = reinterpret_cast<DirectX::PackedVector::HALF const*>(static_cast<unsigned char const*>(cm.pData) + y * cm.RowPitch);
        for (int k = 0; k < 4; ++k) out[k] = DirectX::PackedVector::XMConvertHalfToFloat(row[x * 4 + k]);
    };
    auto readDS = [&](UINT x, UINT y, float& outD, std::uint8_t& outS) {
        auto const* row = reinterpret_cast<std::uint32_t const*>(static_cast<unsigned char const*>(dm.pData) + y * dm.RowPitch);
        std::uint32_t const v = row[x];
        outD = static_cast<float>(v & 0x00FFFFFFu) / 16777215.0f;
        outS = static_cast<std::uint8_t>(v >> 24);
    };

    // Near half sample (x=64, y=96): native HDR color preserved, near depth converted to full range, stencil preserved.
    float cNear[4]{}, dNear{}; std::uint8_t sNear{};
    readHalf4(64, 96, cNear);
    readDS(64, 96, dNear, sNear);
    Check(std::abs(cNear[1] - 3.0f) < 0.05f && std::abs(cNear[3] - 0.9f) < 0.05f, "HDR near colour was not preserved");
    Check(std::abs(dNear - gunFullDepth) < 0.001f, "near depth was not converted to full-range device depth");
    Check(sNear == 0x5A, "8-bit stencil was modified on near pixel");

    // Far half sample (x=300, y=96): warped Pass 0 HDR color (>1.0 preserved!), wall depth synthesized, stencil preserved.
    float cFar[4]{}, dFar{}; std::uint8_t sFar{};
    readHalf4(300, 96, cFar);
    readDS(300, 96, dFar, sFar);
    Check(std::abs(cFar[0] - 2.5f) < 0.05f && std::abs(cFar[3] - 0.75f) < 0.05f, "warped HDR colour was not preserved");
    Check(std::abs(dFar - wallFullDepth) < 0.002f, "warped far depth did not match wall full-range depth");
    Check(sFar == 0x5A, "8-bit stencil was modified on far pixel");

    context->Unmap(cStage.Get(), 0);
    context->Unmap(dStage.Get(), 0);
    std::printf("HdrOpaqueWarp GPU check OK (near d=%.5f/s=0x%02X, far d=%.5f/s=0x%02X, HDR=%.2f)\n",
                dNear, sNear, dFar, sFar, cFar[0]);
}

} // namespace

int main() {
    using namespace mevr::host::alternate_eye;
    const HorizontalWindow eyeFov{-1.31f, 0.89f};
    const auto wider = AdjustHorizontalWindow(eyeFov, 128.0f / 2500.0f);
    const auto aperture = AdjustHorizontalWindow(wider, -128.0f / 2756.0f);
    Check(wider.left < eyeFov.left && wider.right > eyeFov.right, "guard added no horizontal coverage");
    {   // research/78 "The effects' depth under the hybrid": each eye's effects read its own render's depth
        EyeDepthPasses const rightFull = HybridEyeDepthPasses(1, true);
        Check(rightFull.pass[1] == 0 && rightFull.pass[0] == 1, "the right eye full: the eyes did not read their own depth");
        EyeDepthPasses const leftFull = HybridEyeDepthPasses(0, true);
        Check(leftFull.pass[0] == 0 && leftFull.pass[1] == 1, "the left eye full: the eyes did not read their own depth");
        EyeDepthPasses const failed = HybridEyeDepthPasses(1, false);
        Check(failed.pass[0] == 0 && failed.pass[1] == 0, "a hybrid frame that could not warp shows pass 0 in both eyes");
        EyeDepthPasses const none = HybridEyeDepthPasses(-1, true);
        Check(none.pass[0] == 0 && none.pass[1] == 1, "no full eye: pass = eye");
    }
    Check(std::abs(aperture.left - eyeFov.left) < 0.00001f && std::abs(aperture.right - eyeFov.right) < 0.00001f,
          "cropping the guard must restore the original asymmetric frustum");
    {   // research/78 "The hybrid's outer band": an eye rendered over the eyes' union is cropped back to its own view
        const float unionLeft = -1.31f, unionRight = 1.31f;   // a left eye -1.31..0.89 beside its mirror image
        OwnViewCrop left, right, same;
        Check(CropToOwnView(unionLeft, unionRight, -1.31f, 0.89f, 2620, left), "the left eye's crop was refused");
        Check(left.x0 == 0 && left.x1 == 2200 && left.left == unionLeft && std::abs(left.right - 0.89f) < 0.0005f,
              "the left eye's crop is not its own view");
        Check(CropToOwnView(unionLeft, unionRight, -0.89f, 1.31f, 2620, right), "the right eye's crop was refused");
        Check(right.x0 == 420 && right.x1 == 2620 && std::abs(right.left + 0.89f) < 0.0005f && right.right == unionRight,
              "the right eye's crop is not its own view");
        Check(CropToOwnView(-0.5f, 0.5f, -0.5f, 0.5f, 1000, same) && same.x0 == 0 && same.x1 == 1000,
              "an eye whose own view is the union was cropped");
        Check(!CropToOwnView(0.5f, 0.5f, -0.5f, 0.5f, 1000, same) && !CropToOwnView(-0.5f, 0.5f, 0.6f, 0.7f, 1000, same),
              "a degenerate window or a view outside the render was cropped");
    }
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    Check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                     D3D11_SDK_VERSION, &device, nullptr, &context)), "D3D11 WARP unavailable");
    Warp warp;
    Warp hybrid;
    CheckMovingCameras();
    CheckMovingHistory(device.Get(), context.Get());
    CheckEffects(device.Get(), context.Get());
    CheckHdrOpaqueWarp(device.Get(), context.Get());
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
