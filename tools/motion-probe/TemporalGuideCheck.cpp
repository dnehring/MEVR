// SPDX-License-Identifier: MIT
#include "plugin/TemporalGuides.hpp"
#include <DirectXPackedVector.h>
#include <cmath>
#include <d3dcompiler.h>
#include <stdexcept>
#include <vector>

namespace {
using namespace mevr::host::depth_layer;
using Microsoft::WRL::ComPtr;
void Check(bool ok, char const *why) {
    if (!ok)
        throw std::runtime_error(why);
}
void Ok(HRESULT hr) {
    Check(SUCCEEDED(hr), "temporal guide WARP setup failed");
}
} // namespace

void CheckTemporalGuides() {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> c;
    Ok(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr,
                         &c));
    constexpr char vs[] = "float4 main(uint i: SV_VertexID):SV_Position {float2 uv=float2((i<<1)&2,i&2); return "
                          "float4(uv*float2(2,-2)+float2(-1,1),0,1);}";
    ComPtr<ID3DBlob> code;
    Ok(D3DCompile(vs, sizeof(vs) - 1, "test", nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr));
    ComPtr<ID3D11VertexShader> shader;
    Ok(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader));
    c->VSSetShader(shader.Get(), nullptr, 0);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    constexpr UINT w = 32, h = 16;
    auto texture = [&](DXGI_FORMAT format, void const *pixels, UINT pitch) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = w;
        d.Height = h;
        d.Format = format;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{pixels, pitch, 0};
        ComPtr<ID3D11Texture2D> out;
        Ok(device->CreateTexture2D(&d, &init, &out));
        return out;
    };
    std::vector<float> worldDepth(w * h, .5f), finalDepth(w * h, 1.0f);
    std::vector<UINT> colours(w * h, 0xff000000);
    finalDepth[8 * w + 12] = .5f; // same depth, different surface
    worldDepth[8 * w + 17] = worldDepth[8 * w + 18] = .1f; // 0.56 m from the eye, in the world pass
    Copy world, final;
    world.texture = texture(DXGI_FORMAT_R32_FLOAT, worldDepth.data(), w * 4);
    final.texture = texture(DXGI_FORMAT_R32_FLOAT, finalDepth.data(), w * 4);
    Ok(device->CreateShaderResourceView(world.texture.Get(), nullptr, &world.view));
    Ok(device->CreateShaderResourceView(final.texture.Get(), nullptr, &final.view));
    auto colour = texture(DXGI_FORMAT_R8G8B8A8_UNORM, colours.data(), w * 4);
    capture::EyeDepth eye{};
    eye.world = eye.final = true;
    eye.worldCopy = &world;
    eye.finalCopy = &final;
    eye.srcWidth = w;
    eye.srcHeight = h;
    eye.choice.source = core::Source::Compose;
    eye.renderView.emplace();
    eye.projection = {1, 1, -1, 0};
    eye.jitterNdc.emplace();
    eye.renderView->tvp = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, -1, 0};
    MevrSeams::DepthLayerFrame frame{};
    frame.context = c.Get();
    frame.colour[0] = colour.Get();
    frame.worldIdentity = 42;
    frame.captureSequence = 7;
    TemporalGuides guides;
    auto draw = [&](UINT submit) { return guides.Draw(device.Get(), frame, 0, eye, submit, 1, 2); };
    auto seed = draw(20);
    Check(seed.texture && !seed.previousPair, "first eye frame reused history");
    colours[8 * w + 12] = 0xffffffff;
    c->UpdateSubresource(colour.Get(), 0, nullptr, colours.data(), w * 4, 0);
    frame.captureSequence++;
    (*eye.jitterNdc)[0] = .5f / w;
    eye.renderView->tvp[8] = (*eye.jitterNdc)[0]; // geometry moves +1/4 pixel, camera stays still
    auto sample = draw(21);
    Check(sample.previousPair == 7, "lost consecutive frame");
    D3D11_TEXTURE2D_DESC desc{};
    sample.texture->GetDesc(&desc);
    desc.BindFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Ok(device->CreateTexture2D(&desc, nullptr, &staging));
    c->CopyResource(staging.Get(), sample.texture);
    D3D11_MAPPED_SUBRESOURCE map{};
    Ok(c->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map));
    auto pixel = [&](UINT x, UINT component) {
        auto row = static_cast<std::uint8_t const *>(map.pData) + 8 * map.RowPitch;
        return DirectX::PackedVector::XMConvertHalfToFloat(
            reinterpret_cast<std::uint16_t const *>(row)[4 * x + component]);
    };
    bool correct = std::fabs(pixel(7, 0)) < .001f && pixel(7, 2) == 0 && pixel(7, 3) == 0 && pixel(12, 2) > .99f &&
                   pixel(12, 3) > 2.99f && pixel(13, 3) == 2 && pixel(18, 2) == 0 && pixel(18, 3) == 2;
    c->Unmap(staging.Get(), 0);
    Check(correct, "jitter removal, foreground rejection, or previous foreground tap failed");
    frame.captureSequence += 2;
    Check(!draw(22).previousPair, "skipped render pair reused history");
    frame.captureSequence++;
    Check(!draw(24).previousPair, "skipped Present reused history");
    frame.captureSequence++;
    frame.worldIdentity++;
    Check(!draw(25).previousPair, "changed world reused history");
    frame.captureSequence++;
    eye.renderView->preViewTranslation[0] = 200;
    Check(!draw(26).previousPair, "camera cut reused history");
    frame.captureSequence++;
    eye.jitterNdc.reset();
    Check(!draw(27).texture, "an unmatched render latch produced a guide");
    frame.captureSequence++;
    eye.jitterNdc.emplace();
    auto recovered = draw(28);
    Check(recovered.texture && !recovered.previousPair, "lost eye kept stale history");
    frame.captureSequence++;
    Check(draw(29).previousPair == recovered.pair, "history did not recover on the next pair");
    TemporalGuides otherEye;
    auto other = otherEye.Draw(device.Get(), frame, 0, eye, 29, 1, 2);
    Check(other.texture && !other.previousPair, "new eye inherited another eye's history");
    // Perspective itself is unchanged. A tiny residual camera translation (measured
    // on Ilos with a holstered pistol) moves the TVP's fourth row, including W.
    eye.renderView->tvp[14] += .01f;
    eye.renderView->tvp[15] = .01f;
    auto previous = frame.captureSequence++;
    Check(draw(30).previousPair == previous, "translated camera lost its motion guide");
    frame.captureSequence++;
    eye.projection = {};
    Check(!draw(31).texture, "missing projection produced a guide");

    // ME2's left capture has only RENDER_TARGET binding. Its other source is
    // the backbuffer, which must not be retained. Read back the guide history
    // to check the actual colour copy and the single complete depth surface.
    D3D11_TEXTURE2D_DESC rt{};
    colour->GetDesc(&rt);
    rt.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> backbuffer;
    Ok(device->CreateTexture2D(&rt, nullptr, &backbuffer));
    c->CopyResource(backbuffer.Get(), colour.Get());
    frame.colour[0] = backbuffer.Get();
    eye.copyColour = true;
    eye.singleDepthComplete = true;
    eye.projection = {1,1,-1,0};
    eye.final = false;
    eye.choice = {core::Source::WorldOnly, core::SourceWhy::ForegroundDrewNothing};
    frame.captureSequence++;
    auto whole = draw(32);
    Check(whole.depthLuma && whole.colour, "render-target-only colour or the complete world depth was lost");
    ComPtr<ID3D11Resource> history;
    whole.depthLuma->GetResource(&history);
    desc.Format = DXGI_FORMAT_R32G32_FLOAT;
    ComPtr<ID3D11Texture2D> readable;
    Ok(device->CreateTexture2D(&desc, nullptr, &readable));
    c->CopyResource(readable.Get(), history.Get());
    Ok(c->Map(readable.Get(), 0, D3D11_MAP_READ, 0, &map));
    auto const* row = reinterpret_cast<float const*>(static_cast<unsigned char const*>(map.pData) + 8 * map.RowPitch);
    bool const wholeOk = row[24] == .5f && std::fabs(row[25]-1.f) < .001f && std::fabs(row[36]+.1f) < .001f;
    c->Unmap(readable.Get(), 0);
    Check(wholeOk, "single-surface device depth, near-field mask or source luma differed");
    eye.world = false;
    eye.final = true;
    eye.choice = {core::Source::FinalOnly, core::SourceWhy::NoForegroundClear};
    frame.captureSequence++;
    Check(draw(33).previousPair == whole.pair, "complete final depth lost the previous frame");
    eye.choice.why = core::SourceWhy::NoWorldCopy;
    eye.singleDepthComplete = false;
    Check(!draw(34).texture, "partial final depth supplied a guide");
}
