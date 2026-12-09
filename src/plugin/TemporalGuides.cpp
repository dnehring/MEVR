// SPDX-License-Identifier: MIT
#include "plugin/TemporalGuides.hpp"
#include "core/Log.hpp"
#include "core/vr/TemporalGuideShader.hpp"
#include <cmath>
#include <d3dcompiler.h>

namespace mevr::host::depth_layer {
namespace {
using vr::screen_matrix::Mat4;
struct Constants {
    Mat4 transform;
    UINT width, height;
    float clear, infinity;
    std::array<float, 2> jitterDifference;
    UINT valid, compose;
    float currentInfinity, nearInverseDistance;
    float reserved[2];
};
static_assert(sizeof(Constants) == 112);

bool CameraContinuous(vr::motion_capture::View const &a, vr::motion_capture::View const &b, float scale) {
    float square = 0, forwardDot = 0;
    for (int i = 0; i < 3; ++i) {
        float delta = a.preViewTranslation[i] - b.preViewTranslation[i];
        square += delta * delta;
        forwardDot += a.tvp[i * 4 + 3] * b.tvp[i * 4 + 3];
    }
    return scale > 0 && square < scale * scale && forwardDot > 0.8660254f;
}
} // namespace

bool TemporalGuides::Prepare(ID3D11Device *device, UINT width, UINT height) {
    if (device == device_.Get() && width == width_ && height == height_ && (ready_ || GetTickCount64() < retryAtMs_))
        return ready_;
    *this = {};
    device_ = device;
    width_ = width;
    height_ = height;
    retryAtMs_ = GetTickCount64() + 5000;
    Ptr<ID3DBlob> code, error;
    auto const &source = vr::motion_capture::kTemporalGuideShader;
    if (FAILED(D3DCompile(source, sizeof(source) - 1, "temporal guide", nullptr, nullptr, "main", "ps_5_0", 0, 0, &code,
                          &error))) {
        log::Warn("temporal guide shader: {}",
                  error ? static_cast<char const *>(error->GetBufferPointer()) : "compile failed");
        return false;
    }
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(Constants);
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader_)) ||
        FAILED(device->CreateBuffer(&cb, nullptr, &constants_)))
        return false;
    auto make = [&](Surface &surface, DXGI_FORMAT format, bool input) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = width;
        d.Height = height;
        d.Format = format;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        return SUCCEEDED(device->CreateTexture2D(&d, nullptr, &surface.texture)) &&
               SUCCEEDED(device->CreateRenderTargetView(surface.texture.Get(), nullptr, &surface.target)) &&
               (!input || SUCCEEDED(device->CreateShaderResourceView(surface.texture.Get(), nullptr, &surface.input)));
    };
    ready_ = make(history_[0], DXGI_FORMAT_R32G32_FLOAT, true) && make(history_[1], DXGI_FORMAT_R32G32_FLOAT, true) &&
             make(guide_, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
    if (!ready_)
        log::Warn("temporal guides: failed to allocate {} x {} targets", width, height);
    return ready_;
}

ID3D11ShaderResourceView *TemporalGuides::ColourView(ID3D11Texture2D *texture, DXGI_FORMAT format) {
    for (auto const &bank : colours_)
        if (bank.texture == texture)
            return bank.view.Get();
    D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srv.Texture2D.MipLevels = 1;
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        break;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        srv.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        break;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        srv.Format = DXGI_FORMAT_R10G10B10A2_UNORM;
        break;
    default:
        srv.Format = format;
        break;
    }
    Ptr<ID3D11ShaderResourceView> colour;
    if (FAILED(device_->CreateShaderResourceView(texture, &srv, &colour)))
        return nullptr;
    auto &bank = colours_[nextColour_++ % colours_.size()];
    bank = {texture, std::move(colour)};
    return bank.view.Get();
}

GuideSample TemporalGuides::Draw(ID3D11Device *device, MevrSeams::DepthLayerFrame const &frame, int pass,
                                 capture::EyeDepth const &eye, std::uint64_t submit, std::uint64_t epoch, float scale,
                                 std::uint64_t stride) {
    if (!eye.renderView || !frame.colour[pass])
        return {};
    bool const compose = eye.choice.source == core::Source::Compose;
    auto* world = eye.world && eye.worldCopy ? eye.worldCopy->view.Get() : nullptr;
    auto* final = eye.final && eye.finalCopy ? eye.finalCopy->view.Get() : nullptr;
    // In automatic mode ME2 may have a single complete surface. A failed world
    // copy or an explicitly selected partial depth is unsuitable for SR.
    auto* whole = eye.choice.source == core::Source::WorldOnly ? world : final;
    if (compose ? (!world || !final) : (!eye.singleDepthComplete || !whole)) return {};
    D3D11_TEXTURE2D_DESC desc{};
    frame.colour[pass]->GetDesc(&desc);
    if (desc.Width != eye.srcWidth || desc.Height != eye.srcHeight || desc.SampleDesc.Count != 1 ||
        !Prepare(device, desc.Width, desc.Height))
        return {};
    auto const &now = *eye.renderView;
    // A translated view can retain a small translation at Ilos world coordinates.
    // Its TVP[15] is then nonzero even though the captured projection is perspective.
    auto const& p = eye.projection;
    if (!eye.jitterNdc || !core::FromProjection(p, scale).valid)
        return {};
    auto* source = frame.colour[pass];
    if (eye.copyColour) {
        // Keep both eyes readable until NGX evaluates the pair. Caching an SRV
        // on the game's backbuffer would also hold it across a DXGI resize.
        if (!colourCopy_ || colourCopyFormat_ != desc.Format) {
            D3D11_TEXTURE2D_DESC copy{};
            copy.Width = desc.Width;
            copy.Height = desc.Height;
            copy.Format = desc.Format;
            copy.ArraySize = copy.MipLevels = copy.SampleDesc.Count = 1;
            copy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(device->CreateTexture2D(&copy, nullptr, colourCopy_.ReleaseAndGetAddressOf())))
                return {};
            colourCopyFormat_ = desc.Format;
        }
        frame.context->CopySubresourceRegion(colourCopy_.Get(), 0, 0, 0, 0, source, 0, nullptr);
        source = colourCopy_.Get();
    }
    auto *colour = ColourView(source, desc.Format);
    if (!colour) return {};
    std::array<float, 2> jitter{(*eye.jitterNdc)[0] * width_ * .5f, -(*eye.jitterNdc)[1] * height_ * .5f};
    Constants k{};
    k.compose = compose;
    k.width = width_;
    k.height = height_;
    k.clear = eye.foregroundClear;
    k.currentInfinity = p.p10 / p.p11;
    k.nearInverseDistance = std::abs(p.p14 / p.p11) / (.60f * scale);
    // The eye's previous frame: the last one (stride 1), or with ME2's alternate frame warping the one before (stride 2).
    bool const recent = submit > submit_ && submit - submit_ <= stride && frame.captureSequence > pair_ &&
                        frame.captureSequence - pair_ <= stride;
    if (pair_ && recent && epoch == epoch_ && frame.worldIdentity == world_ && CameraContinuous(now, view_, scale)) {
        auto m =
            vr::screen_matrix::ClipToPrevious(now.tvp, now.preViewTranslation, view_.tvp, view_.preViewTranslation);
        if (m) {
            k.valid = 1;
            k.transform = *m;
            k.infinity = infinity_;
            k.jitterDifference = {jitter_[0] - jitter[0], jitter_[1] - jitter[1]};
        }
    }
    auto *c = frame.context;
    ID3D11RenderTargetView *outputs[]{history_[bank_ ^ 1].target.Get(), guide_.target.Get()};
    c->OMSetRenderTargets(2, outputs, nullptr);
    D3D11_VIEWPORT vp{0, 0, static_cast<float>(width_), static_cast<float>(height_), 0, 1};
    c->RSSetViewports(1, &vp);
    c->PSSetShader(shader_.Get(), nullptr, 0);
    c->UpdateSubresource(constants_.Get(), 0, nullptr, &k, 0, 0);
    auto *cb = constants_.Get();
    c->PSSetConstantBuffers(0, 1, &cb);
    ID3D11ShaderResourceView *inputs[]{compose ? world : whole, compose ? final : nullptr,
                                       history_[bank_].input.Get(), colour};
    c->PSSetShaderResources(0, 4, inputs);
    c->Draw(3, 0);
    ID3D11ShaderResourceView *none[4]{};
    c->PSSetShaderResources(0, 4, none);
    c->OMSetRenderTargets(0, nullptr, nullptr);
    GuideSample result{guide_.texture.Get(), k.valid ? pair_ : 0, frame.captureSequence, jitter_, jitter};
    result.colour = colour;
    result.depthLuma = history_[bank_ ^ 1].input.Get();
    result.motion = guide_.input.Get();
    bank_ ^= 1;
    view_ = now;
    infinity_ = k.currentInfinity;
    jitter_ = jitter;
    world_ = frame.worldIdentity;
    pair_ = frame.captureSequence;
    submit_ = submit;
    epoch_ = epoch;
    return result;
}
} // namespace mevr::host::depth_layer
