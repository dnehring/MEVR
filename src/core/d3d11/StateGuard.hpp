// SPDX-License-Identifier: MIT
#pragma once

#include <d3d11.h>

#include <algorithm>

// Shared D3D11 immediate-context state guard for host overlays, blits, depth/warp passes, and menus.
// Saves every pipeline slot a custom pass may touch and restores them on scope exit:
// - ALWAYS saves and unbinds Geometry, Hull, and Domain shaders while alive (UE3 leaves GS/HS/DS bound
//   between draws, which silently breaks fullscreen passes that forget to unbind them).
// - ALWAYS clears PS (and optional CS) SRVs before restoring RTVs/DSV so an SRV bound by our pass cannot
//   trigger D3D11 RTV/SRV hazard unbinding on the game's render targets.
namespace mevr::d3d11 {

inline constexpr UINT kMaxGuardSlots = 12;
inline constexpr UINT kMaxGuardUavs = 6;
inline constexpr UINT kGuardViewports = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;

struct StateGuardOptions {
    UINT psSrvs = 2;
    UINT psCbs = 2;
    UINT vsCbs = 2;
    UINT psSamplers = 1;
    bool saveCompute = false;
    UINT csSrvs = 4;
    UINT csCbs = 2;
    UINT csUavs = 2;
    UINT csSamplers = 1;
    bool clearTessAndGeom = true;
};

class StateGuard {
public:
    explicit StateGuard(ID3D11DeviceContext* c, StateGuardOptions const& opts = {})
        : c_(c),
          psSrvs_((std::min)(opts.psSrvs, kMaxGuardSlots)),
          psCbs_((std::min)(opts.psCbs, kMaxGuardSlots)),
          vsCbs_((std::min)(opts.vsCbs, kMaxGuardSlots)),
          psSamplers_((std::min)(opts.psSamplers, kMaxGuardSlots)),
          saveCompute_(opts.saveCompute),
          csSrvs_((std::min)(opts.csSrvs, kMaxGuardSlots)),
          csCbs_((std::min)(opts.csCbs, kMaxGuardSlots)),
          csUavs_((std::min)(opts.csUavs, kMaxGuardUavs)),
          csSamplers_((std::min)(opts.csSamplers, kMaxGuardSlots)) {
        if (c_ == nullptr) {
            return;
        }
        c_->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs_, &dsv_);
        c_->OMGetBlendState(&blend_, blendFactor_, &sampleMask_);
        c_->OMGetDepthStencilState(&depth_, &stencilRef_);
        c_->RSGetState(&raster_);
        viewportCount_ = kGuardViewports;
        c_->RSGetViewports(&viewportCount_, viewports_);
        scissorCount_ = kGuardViewports;
        c_->RSGetScissorRects(&scissorCount_, scissors_);
        c_->IAGetInputLayout(&layout_);
        c_->IAGetPrimitiveTopology(&topology_);
        c_->IAGetVertexBuffers(0, 1, &vb_, &vbStride_, &vbOffset_);
        c_->IAGetIndexBuffer(&ib_, &ibFormat_, &ibOffset_);
        c_->VSGetShader(&vs_, nullptr, nullptr);
        if (vsCbs_ > 0) {
            c_->VSGetConstantBuffers(0, vsCbs_, vsCb_);
        }
        c_->PSGetShader(&ps_, nullptr, nullptr);
        if (psCbs_ > 0) {
            c_->PSGetConstantBuffers(0, psCbs_, psCb_);
        }
        if (psSrvs_ > 0) {
            c_->PSGetShaderResources(0, psSrvs_, psSrv_);
        }
        if (psSamplers_ > 0) {
            c_->PSGetSamplers(0, psSamplers_, psSampler_);
        }
        c_->GSGetShader(&gs_, nullptr, nullptr);
        c_->HSGetShader(&hs_, nullptr, nullptr);
        c_->DSGetShader(&ds_, nullptr, nullptr);
        if (opts.clearTessAndGeom) {
            c_->GSSetShader(nullptr, nullptr, 0);
            c_->HSSetShader(nullptr, nullptr, 0);
            c_->DSSetShader(nullptr, nullptr, 0);
        }
        if (saveCompute_) {
            c_->CSGetShader(&cs_, nullptr, nullptr);
            if (csCbs_ > 0) {
                c_->CSGetConstantBuffers(0, csCbs_, csCb_);
            }
            if (csSrvs_ > 0) {
                c_->CSGetShaderResources(0, csSrvs_, csSrv_);
            }
            if (csUavs_ > 0) {
                c_->CSGetUnorderedAccessViews(0, csUavs_, csUav_);
            }
            if (csSamplers_ > 0) {
                c_->CSGetSamplers(0, csSamplers_, csSampler_);
            }
        }
    }

    ~StateGuard() {
        if (c_ == nullptr) {
            return;
        }
        // Clear bound SRVs and UAVs first so our resources cannot hazard-collide with restored RTVs/DSV.
        ID3D11ShaderResourceView* const noSrvs[kMaxGuardSlots] = {};
        if (psSrvs_ > 0) {
            c_->PSSetShaderResources(0, psSrvs_, noSrvs);
        }
        if (saveCompute_) {
            if (csSrvs_ > 0) {
                c_->CSSetShaderResources(0, csSrvs_, noSrvs);
            }
            if (csUavs_ > 0) {
                ID3D11UnorderedAccessView* const noUavs[kMaxGuardUavs] = {};
                c_->CSSetUnorderedAccessViews(0, csUavs_, noUavs, nullptr);
            }
        }
        c_->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs_, dsv_);
        c_->OMSetBlendState(blend_, blendFactor_, sampleMask_);
        c_->OMSetDepthStencilState(depth_, stencilRef_);
        c_->RSSetState(raster_);
        c_->RSSetViewports(viewportCount_, viewports_);
        c_->RSSetScissorRects(scissorCount_, scissors_);
        c_->IASetInputLayout(layout_);
        c_->IASetPrimitiveTopology(topology_);
        c_->IASetVertexBuffers(0, 1, &vb_, &vbStride_, &vbOffset_);
        c_->IASetIndexBuffer(ib_, ibFormat_, ibOffset_);
        c_->VSSetShader(vs_, nullptr, 0);
        if (vsCbs_ > 0) {
            c_->VSSetConstantBuffers(0, vsCbs_, vsCb_);
        }
        c_->PSSetShader(ps_, nullptr, 0);
        if (psCbs_ > 0) {
            c_->PSSetConstantBuffers(0, psCbs_, psCb_);
        }
        if (psSrvs_ > 0) {
            c_->PSSetShaderResources(0, psSrvs_, psSrv_);
        }
        if (psSamplers_ > 0) {
            c_->PSSetSamplers(0, psSamplers_, psSampler_);
        }
        c_->GSSetShader(gs_, nullptr, 0);
        c_->HSSetShader(hs_, nullptr, 0);
        c_->DSSetShader(ds_, nullptr, 0);
        if (saveCompute_) {
            c_->CSSetShader(cs_, nullptr, 0);
            if (csCbs_ > 0) {
                c_->CSSetConstantBuffers(0, csCbs_, csCb_);
            }
            if (csSrvs_ > 0) {
                c_->CSSetShaderResources(0, csSrvs_, csSrv_);
            }
            if (csUavs_ > 0) {
                c_->CSSetUnorderedAccessViews(0, csUavs_, csUav_, nullptr);
            }
            if (csSamplers_ > 0) {
                c_->CSSetSamplers(0, csSamplers_, csSampler_);
            }
        }

        for (auto*& r : rtvs_) {
            Release(r);
        }
        Release(dsv_);
        Release(blend_);
        Release(depth_);
        Release(raster_);
        Release(layout_);
        Release(vb_);
        Release(ib_);
        Release(vs_);
        Release(ps_);
        Release(gs_);
        Release(hs_);
        Release(ds_);
        Release(cs_);
        for (UINT i = 0; i < vsCbs_; ++i) {
            Release(vsCb_[i]);
        }
        for (UINT i = 0; i < psCbs_; ++i) {
            Release(psCb_[i]);
        }
        for (UINT i = 0; i < psSrvs_; ++i) {
            Release(psSrv_[i]);
        }
        for (UINT i = 0; i < psSamplers_; ++i) {
            Release(psSampler_[i]);
        }
        if (saveCompute_) {
            for (UINT i = 0; i < csCbs_; ++i) {
                Release(csCb_[i]);
            }
            for (UINT i = 0; i < csSrvs_; ++i) {
                Release(csSrv_[i]);
            }
            for (UINT i = 0; i < csUavs_; ++i) {
                Release(csUav_[i]);
            }
            for (UINT i = 0; i < csSamplers_; ++i) {
                Release(csSampler_[i]);
            }
        }
    }

    StateGuard(StateGuard const&) = delete;
    StateGuard& operator=(StateGuard const&) = delete;

private:
    template <typename T>
    static void Release(T*& p) {
        if (p != nullptr) {
            p->Release();
            p = nullptr;
        }
    }

    ID3D11DeviceContext* c_ = nullptr;
    UINT psSrvs_ = 0;
    UINT psCbs_ = 0;
    UINT vsCbs_ = 0;
    UINT psSamplers_ = 0;
    bool saveCompute_ = false;
    UINT csSrvs_ = 0;
    UINT csCbs_ = 0;
    UINT csUavs_ = 0;
    UINT csSamplers_ = 0;

    ID3D11RenderTargetView* rtvs_[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
    ID3D11DepthStencilView* dsv_ = nullptr;
    ID3D11BlendState* blend_ = nullptr;
    FLOAT blendFactor_[4] = {};
    UINT sampleMask_ = 0;
    ID3D11DepthStencilState* depth_ = nullptr;
    UINT stencilRef_ = 0;
    ID3D11RasterizerState* raster_ = nullptr;
    UINT viewportCount_ = 0;
    D3D11_VIEWPORT viewports_[kGuardViewports] = {};
    UINT scissorCount_ = 0;
    D3D11_RECT scissors_[kGuardViewports] = {};
    ID3D11InputLayout* layout_ = nullptr;
    D3D11_PRIMITIVE_TOPOLOGY topology_ = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    ID3D11Buffer* vb_ = nullptr;
    UINT vbStride_ = 0;
    UINT vbOffset_ = 0;
    ID3D11Buffer* ib_ = nullptr;
    DXGI_FORMAT ibFormat_ = DXGI_FORMAT_UNKNOWN;
    UINT ibOffset_ = 0;
    ID3D11VertexShader* vs_ = nullptr;
    ID3D11Buffer* vsCb_[kMaxGuardSlots] = {};
    ID3D11PixelShader* ps_ = nullptr;
    ID3D11Buffer* psCb_[kMaxGuardSlots] = {};
    ID3D11ShaderResourceView* psSrv_[kMaxGuardSlots] = {};
    ID3D11SamplerState* psSampler_[kMaxGuardSlots] = {};
    ID3D11GeometryShader* gs_ = nullptr;
    ID3D11HullShader* hs_ = nullptr;
    ID3D11DomainShader* ds_ = nullptr;
    ID3D11ComputeShader* cs_ = nullptr;
    ID3D11Buffer* csCb_[kMaxGuardSlots] = {};
    ID3D11ShaderResourceView* csSrv_[kMaxGuardSlots] = {};
    ID3D11UnorderedAccessView* csUav_[kMaxGuardUavs] = {};
    ID3D11SamplerState* csSampler_[kMaxGuardSlots] = {};
};

} // namespace mevr::d3d11
