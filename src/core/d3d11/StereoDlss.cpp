// SPDX-License-Identifier: MIT
#include "core/d3d11/StereoDlss.hpp"
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_d3d.h>
#ifdef MEVR_WITH_CHEEKY
#include <foveation.hpp>
#include <d3d11_composite_shader.hpp>
#endif
#include <format>
#include <stdexcept>
#include <string_view>

namespace mevr::dlss {
namespace {
using Microsoft::WRL::ComPtr;
void Check(HRESULT r, const char *what) {
    if (FAILED(r))
        throw std::runtime_error(std::format("{} (HRESULT {:#x})", what, static_cast<unsigned>(r)));
}
void Ngx(NVSDK_NGX_Result r, const char *what) {
    if (NVSDK_NGX_FAILED(r))
        throw std::runtime_error(std::format("{} (NGX {:#x})", what, static_cast<unsigned>(r)));
}
ComPtr<ID3D11ComputeShader> Shader(ID3D11Device *d, std::string_view source, const char *entry) {
    ComPtr<ID3DBlob> code, errors;
    HRESULT hr =
        D3DCompile(source.data(), source.size(), entry, nullptr, nullptr, entry, "cs_5_0", 0, 0, &code, &errors);
    if (FAILED(hr) && errors)
        throw std::runtime_error(static_cast<const char *>(errors->GetBufferPointer()));
    Check(hr, entry);
    ComPtr<ID3D11ComputeShader> shader;
    Check(d->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), entry);
    return shader;
}
struct Surface {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11UnorderedAccessView> uav;
    ComPtr<ID3D11ShaderResourceView> srv;
    void Create(ID3D11Device *d, UINT w, UINT h, DXGI_FORMAT format) {
        D3D11_TEXTURE2D_DESC t{};
        t.Width = w;
        t.Height = h;
        t.Format = format;
        t.ArraySize = t.MipLevels = t.SampleDesc.Count = 1;
        t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        Check(d->CreateTexture2D(&t, nullptr, &texture), "SR texture");
        Check(d->CreateUnorderedAccessView(texture.Get(), nullptr, &uav), "SR UAV");
        Check(d->CreateShaderResourceView(texture.Get(), nullptr, &srv), "SR view");
    }
};
// The first 128 bytes match v0.7.0's D3D11 shader (the D3D12 layout has a different tail).
struct Constants {
    UINT output[2], origin[2], inputBase[2], inputSize[2], rectBase[2], rectSize[2];
    float shapeWidth, shapeHeight, offsetX, offsetY, roundness, feather;
    UINT dlssOrigin[2], alignment;
    float nextX, nextY;
    UINT showNext, nrBase[2], nrSize[2];
    float nrRoundness;
    UINT showNr, padding[2];
};
static_assert(sizeof(Constants) == 128);
constexpr char packShader[] = R"(
Texture2D<float4> colour : register(t0);
Texture2D<float2> history : register(t1);
Texture2D<float4> guide : register(t2);
RWTexture2D<float4> outColour : register(u0);
RWTexture2D<float> outDepth : register(u1);
RWTexture2D<float2> outMotion : register(u2);
cbuffer Crop : register(b0) { uint2 base, size; };
[numthreads(16,16,1)] void Pack(uint3 p : SV_DispatchThreadID) {
    if (any(p.xy >= size)) return;
    int3 q = int3(p.xy + base, 0);
    outColour[p.xy] = colour.Load(q);
    outDepth[p.xy] = abs(history.Load(q).x);
    outMotion[p.xy] = guide.Load(q).xy;
})";
// RCAS, the sharpening half of AMD FidelityFX FSR 1 (MIT; research/78 "Exhausting DLSS"), on DLSS's 8-bit output: each
// pixel against its four neighbours, its lobe held back where that would clip the ring's range. Without FSR's denoise.
constexpr char rcasShader[] = R"(
Texture2D<float4> source : register(t0);
RWTexture2D<float4> sharpened : register(u0);
cbuffer Rcas : register(b0) { uint2 size; float scale; uint unused; };
float3 At(int2 p) { return source.Load(int3(clamp(p, int2(0, 0), int2(size) - 1), 0)).rgb; }
[numthreads(16,16,1)] void Rcas(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    int2 p = int2(id.xy);
    float4 centre = source.Load(int3(p, 0));
    float3 b = At(p + int2(0, -1)), d = At(p + int2(-1, 0)), e = centre.rgb, f = At(p + int2(1, 0)), h = At(p + int2(0, 1));
    float3 mn4 = min(min(b, d), min(f, h));
    float3 mx4 = max(max(b, d), max(f, h));
    float3 hitMin = min(mn4, e) / (4.0 * mx4 + 1e-5);
    float3 hitMax = (1.0 - max(mx4, e)) / (4.0 * mn4 - 4.0 - 1e-5);
    float3 lobes = max(-hitMin, hitMax);
    float lobe = max(-0.1875, min(max(lobes.r, max(lobes.g, lobes.b)), 0.0)) * scale;
    sharpened[id.xy] = float4(saturate((lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0)), centre.a);
})";
struct Saved {
    ID3D11DeviceContext1 *ctx;
    ComPtr<ID3DDeviceContextState> previous;
    Saved(ID3D11DeviceContext1 *c, ID3DDeviceContextState *isolated) : ctx(c) {
        ctx->SwapDeviceContextState(isolated, &previous);
    }
    ~Saved() {
        ctx->ClearState();
        ctx->SwapDeviceContextState(previous.Get(), nullptr);
    }
};
} // namespace
struct Stereo::Impl {
    Grid grid{};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext1> ctx;
    ComPtr<ID3DDeviceContextState> isolated;
    NVSDK_NGX_Parameter *caps{};
    bool initialized{};
    std::array<bool, 2> needReset{true, true}; // per eye: an eye evaluated alone (AFW) keeps its own history
    NVSDK_NGX_Handle *handle[2]{};
    NVSDK_NGX_Parameter *params[2]{};
    UINT iw{}, ih{}, ow{}, oh{}, bx{}, by{};
    std::array<std::array<UINT, 2>, 2> previousOrigin{};
    std::array<UINT, 2> recommended{};
    ComPtr<ID3D11ComputeShader> pack, composite, rcas;
    ComPtr<ID3D11Buffer> constants;
    Constants layout{};
    Surface colour, depth, motion, model[2], composed[2], sharpened[2];
    float sharpening{};
    void Shutdown() noexcept {
        if (initialized && ctx && isolated && device) {
            Saved scope(ctx.Get(), isolated.Get());
            for (auto *&h : handle) {
                if (h) {
                    NVSDK_NGX_D3D11_ReleaseFeature(h);
                    h = nullptr;
                }
            }
            for (auto *&p : params) {
                if (p) {
                    NVSDK_NGX_D3D11_DestroyParameters(p);
                    p = nullptr;
                }
            }
            if (caps) {
                NVSDK_NGX_D3D11_DestroyParameters(caps);
                caps = nullptr;
            }
            NVSDK_NGX_D3D11_Shutdown1(device.Get());
        }
        initialized = false;
        for (auto &s : sharpened) s = {};
        for (auto &s : composed) s = {};
        for (auto &s : model) s = {};
        motion = {};
        depth = {};
        colour = {};
        constants.Reset();
        rcas.Reset();
        composite.Reset();
        pack.Reset();
        isolated.Reset();
        ctx.Reset();
        device.Reset();
    }
    ~Impl() { Shutdown(); }
    void Dispatch(ID3D11ComputeShader *shader, UINT w, UINT h, ID3D11ShaderResourceView **inputs, UINT ni,
                  ID3D11UnorderedAccessView **outputs, UINT no) {
        auto *cb = constants.Get();
        ctx->CSSetConstantBuffers(0, 1, &cb);
        ctx->CSSetShader(shader, nullptr, 0);
        ctx->CSSetShaderResources(0, ni, inputs);
        ctx->CSSetUnorderedAccessViews(0, no, outputs, nullptr);
        ctx->Dispatch((w + 15) / 16, (h + 15) / 16, 1);
        ID3D11ShaderResourceView *emptyS[3]{};
        ID3D11UnorderedAccessView *emptyU[3]{};
        ctx->CSSetUnorderedAccessViews(0, no, emptyU, nullptr);
        ctx->CSSetShaderResources(0, ni, emptyS);
    }
};
Stereo::Stereo() : impl_(std::make_unique<Impl>()) {}
Stereo::~Stereo() = default;
std::array<UINT, 2> Stereo::RecommendedInput() const { return impl_->recommended; }
void Stereo::SetSharpening(float scale) { impl_->sharpening = scale > 0.f && scale <= 1.f ? scale : 0.f; }
bool FixedFoveaSupported() {
#ifdef MEVR_WITH_CHEEKY
    return true;
#else
    return false;
#endif
}
void Stereo::Open(ID3D11Device *d, Grid grid, const std::filesystem::path &runtimeDir,
                  const std::filesystem::path &cacheDir) {
    auto &s = *impl_;
    if (!d || s.device || !grid.width || !grid.height || !grid.targetWidth || !grid.targetHeight)
        throw std::runtime_error("invalid stereo SR initialization");
    if (!std::filesystem::is_regular_file(runtimeDir / L"nvngx_dlss.dll"))
        throw std::runtime_error("missing nvngx_dlss.dll in the configured SR runtime directory");
    std::filesystem::create_directories(cacheDir);
    try {
    s.grid = grid;
    s.device = d;
    ComPtr<ID3D11Device1> dev;
    Check(d->QueryInterface(IID_PPV_ARGS(&dev)), "D3D11.1 device");
    dev->GetImmediateContext1(&s.ctx);
    auto level = d->GetFeatureLevel();
    const UINT flags = (d->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED)
                           ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0;
    Check(dev->CreateDeviceContextState(flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device), nullptr, &s.isolated),
          "private D3D11 state");
    Saved scope(s.ctx.Get(), s.isolated.Get());
    const wchar_t *path = runtimeDir.c_str();
    NVSDK_NGX_FeatureCommonInfo info{};
    info.PathListInfo = {&path, 1};
    Ngx(NVSDK_NGX_D3D11_Init_with_ProjectID("6f373888-04fa-4d80-bdc4-13208eb3c70c", NVSDK_NGX_ENGINE_TYPE_CUSTOM,
                                            "MEVR", cacheDir.c_str(), d, &info),
        "initialize NGX");
    s.initialized = true;
    Ngx(NVSDK_NGX_D3D11_GetCapabilityParameters(&s.caps), "query NGX capabilities");
    int available{};
    Ngx(s.caps->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available), "query SR availability");
    if (!available)
        throw std::runtime_error("driver reports DLSS SR unavailable");
    s.iw = grid.width;
    s.ih = grid.height;
    s.ow = grid.targetWidth;
    s.oh = grid.targetHeight;
    if (grid.fixedFovea) {
#ifdef MEVR_WITH_CHEEKY
        using namespace cheeky::foveated_dlss;
        FoveationParameters p{.55f, .45f, 0, 0, 1, .08f};
        FoveationGeometry crop{};
        if (!calculate_foveation_geometry(p, s.iw, s.ih, s.ow, s.oh, 0, 0, crop))
            throw std::runtime_error("invalid Cheeky crop");
        s.layout = {{s.ow, s.oh},
                    {},
                    {},
                    {s.iw, s.ih},
                    {crop.output_base_x, crop.output_base_y},
                    {crop.output_width, crop.output_height},
                    p.width,
                    p.height,
                    0,
                    0,
                    p.roundness,
                    p.transition_width};
        s.iw = crop.input_width;
        s.ih = crop.input_height;
        s.bx = crop.input_base_x;
        s.by = crop.input_base_y;
        s.ow = crop.output_width;
        s.oh = crop.output_height;
        s.composite = Shader(d, d3d11_composite_shader_source, "CompositeMain");
#else
        throw std::runtime_error("fixed foveation requires MEVR_CHEEKY_SOURCE");
#endif
    }
    auto quality = NVSDK_NGX_PerfQuality_Value_MaxQuality;
    switch (grid.quality) {
    case Quality::Performance: quality = NVSDK_NGX_PerfQuality_Value_MaxPerf; break;
    case Quality::UltraPerformance: quality = NVSDK_NGX_PerfQuality_Value_UltraPerformance; break;
    case Quality::DLAA: quality = NVSDK_NGX_PerfQuality_Value_DLAA; break;
    case Quality::Balanced: quality = NVSDK_NGX_PerfQuality_Value_Balanced; break;
    case Quality::Quality: break;
    case Quality::UltraQuality: break;   // Quality's feature if its range admits 77%, else DLAA's (below)
    }
    UINT maxW{}, maxH{}, minW{}, minH{};
    float sharpness{};
    Ngx(NGX_DLSS_GET_OPTIMAL_SETTINGS(s.caps, s.ow, s.oh, quality, &s.recommended[0], &s.recommended[1], &maxW, &maxH,
                                      &minW, &minH, &sharpness),
        "query SR dimensions");
    if (grid.quality == Quality::UltraQuality && (s.iw > maxW || s.ih > maxH)) {
        quality = NVSDK_NGX_PerfQuality_Value_DLAA;
        Ngx(NGX_DLSS_GET_OPTIMAL_SETTINGS(s.caps, s.ow, s.oh, quality, &s.recommended[0], &s.recommended[1], &maxW, &maxH,
                                          &minW, &minH, &sharpness),
            "query SR dimensions (Ultra Quality on DLAA's feature)");
    }
    if (s.iw < minW || s.ih < minH || s.iw > maxW || s.ih > maxH)
        throw std::runtime_error(
            std::format("input {}x{} outside driver range {}x{} to {}x{}", s.iw, s.ih, minW, minH, maxW, maxH));
    s.pack = Shader(d, packShader, "Pack");
    s.rcas = Shader(d, rcasShader, "Rcas");
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(Constants);
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    Check(d->CreateBuffer(&cb, nullptr, &s.constants), "SR constants");
    s.colour.Create(d, s.iw, s.ih, DXGI_FORMAT_R8G8B8A8_UNORM);
    s.depth.Create(d, s.iw, s.ih, DXGI_FORMAT_R32_FLOAT);
    s.motion.Create(d, s.iw, s.ih, DXGI_FORMAT_R16G16_FLOAT);
    NVSDK_NGX_DLSS_Create_Params create{};
    create.Feature = {s.iw, s.ih, s.ow, s.oh, quality};
    create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
    for (int e = 0; e < 2; ++e) {
        Ngx(NVSDK_NGX_D3D11_AllocateParameters(&s.params[e]), "allocate eye parameters");
        if (grid.preset) {
            // One model for every tier, so the tier actually created takes it ([Stereo] dlssSrPreset).
            for (char const *hint : {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA,
                                     NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
                                     NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced,
                                     NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
                                     NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance})
                s.params[e]->Set(hint, static_cast<unsigned int>(grid.preset));
        }
        Ngx(NGX_D3D11_CREATE_DLSS_EXT(s.ctx.Get(), &s.handle[e], s.params[e], &create), "create SR eye");
        s.model[e].Create(d, s.ow, s.oh, DXGI_FORMAT_R8G8B8A8_UNORM);
        if (grid.fixedFovea)
            s.composed[e].Create(d, grid.targetWidth, grid.targetHeight, DXGI_FORMAT_R8G8B8A8_UNORM);
    }
    } catch (...) {
        s.Shutdown();
        throw;
    }
}
std::array<ID3D11Texture2D *, 2> Stereo::Evaluate(const std::array<Input, 2> &pair, bool reset) {
    for (auto &i : pair)
        if (!i.colour || !i.taggedDepthLuma || !i.cameraGuide || !impl_->handle[1])
            throw std::runtime_error("incomplete stereo SR pair");
    return {EvaluateEye(0, pair[0], reset), EvaluateEye(1, pair[1], reset)};
}
ID3D11Texture2D *Stereo::EvaluateEye(int e, const Input &i, bool reset) {
    auto &s = *impl_;
    if (e < 0 || e > 1 || !i.colour || !i.taggedDepthLuma || !i.cameraGuide || !s.handle[e])
        throw std::runtime_error("incomplete SR eye");
    bool resetEye = reset || s.needReset[e];
    s.needReset[e] = true;
    Saved scope(s.ctx.Get(), s.isolated.Get());
    ID3D11Texture2D *result{};
    {
#ifdef MEVR_WITH_CHEEKY
        if (s.grid.fixedFovea) {
            using namespace cheeky::foveated_dlss;
            FoveationParameters p{s.layout.shapeWidth, s.layout.shapeHeight, 0, 0,
                                  s.layout.roundness,  s.layout.feather};
            FoveationGeometry geometry{};
            if (!calculate_foveation_geometry_at_center(p, {i.forwardUv[0], i.forwardUv[1], 1}, s.grid.width,
                                                        s.grid.height, s.grid.targetWidth, s.grid.targetHeight, 0, 0,
                                                        geometry))
                throw std::runtime_error("invalid projected fovea centre");
            auto offsets = foveation_offsets_from_geometry(geometry, s.grid.width, s.grid.height);
            s.layout.offsetX = offsets.x;
            s.layout.offsetY = offsets.y;
            s.layout.rectBase[0] = geometry.output_base_x;
            s.layout.rectBase[1] = geometry.output_base_y;
            s.bx = geometry.input_base_x;
            s.by = geometry.input_base_y;
            std::array<UINT, 2> origin{s.bx, s.by};
            resetEye = resetEye || s.previousOrigin[e] != origin;
            s.previousOrigin[e] = origin;
        }
#endif
        std::array<UINT, sizeof(Constants) / sizeof(UINT)> crop{s.bx, s.by, s.iw, s.ih};
        s.ctx->UpdateSubresource(s.constants.Get(), 0, nullptr, crop.data(), 0, 0);
        ID3D11ShaderResourceView *inputs[]{i.colour, i.taggedDepthLuma, i.cameraGuide};
        ID3D11UnorderedAccessView *packed[]{s.colour.uav.Get(), s.depth.uav.Get(), s.motion.uav.Get()};
        s.Dispatch(s.pack.Get(), s.iw, s.ih, inputs, 3, packed, 3);
        NVSDK_NGX_D3D11_DLSS_Eval_Params eval{};
        eval.Feature.pInColor = s.colour.texture.Get();
        eval.Feature.pInOutput = s.model[e].texture.Get();
        eval.pInDepth = s.depth.texture.Get();
        eval.pInMotionVectors = s.motion.texture.Get();
        eval.InRenderSubrectDimensions = {s.iw, s.ih};
        // NGX expects the applied raster displacement in the same +right/+down grid as our guides.
        // The two-axis analytic signal in mevr-ngx-probe checks this sign on the actual SR model.
        eval.InJitterOffsetX = i.rasterShift[0];
        eval.InJitterOffsetY = i.rasterShift[1];
        eval.InMVScaleX = eval.InMVScaleY = 1.f;
        eval.InReset = resetEye;
        Ngx(NGX_D3D11_EVALUATE_DLSS_EXT(s.ctx.Get(), s.handle[e], s.params[e], &eval), "evaluate SR eye");
        s.ctx->ClearState();
        result = s.model[e].texture.Get();
        Surface *reconstructed = &s.model[e];
        if (s.sharpening > 0.f) {
            if (!s.sharpened[e].texture)   // made on first use: two more eye-sized images
                s.sharpened[e].Create(s.device.Get(), s.ow, s.oh, DXGI_FORMAT_R8G8B8A8_UNORM);
            struct {
                UINT size[2];
                float scale;
                UINT unused;
                UINT tail[28];
            } k{{s.ow, s.oh}, s.sharpening, 0, {}};
            static_assert(sizeof(k) == sizeof(Constants));
            s.ctx->UpdateSubresource(s.constants.Get(), 0, nullptr, &k, 0, 0);
            ID3D11ShaderResourceView *source[]{s.model[e].srv.Get()};
            auto *dest = s.sharpened[e].uav.Get();
            s.Dispatch(s.rcas.Get(), s.ow, s.oh, source, 1, &dest, 1);
            reconstructed = &s.sharpened[e];
            result = s.sharpened[e].texture.Get();
        }
        if (s.grid.fixedFovea) {
            s.ctx->UpdateSubresource(s.constants.Get(), 0, nullptr, &s.layout, 0, 0);
            ID3D11ShaderResourceView *source[]{i.colour, reconstructed->srv.Get()};
            auto *dest = s.composed[e].uav.Get();
            s.Dispatch(s.composite.Get(), s.grid.targetWidth, s.grid.targetHeight, source, 2, &dest, 1);
            result = s.composed[e].texture.Get();
        }
    }
    s.needReset[e] = false;
    return result;
}
} // namespace mevr::dlss
