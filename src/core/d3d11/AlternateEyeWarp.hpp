// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/MotionCapture.hpp"

#include <DirectXMath.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cmath>
#include <cstddef>
#include <cstring>

namespace mevr::d3d11::alternate_eye {

using Microsoft::WRL::ComPtr;

struct Camera {
    vr::motion_capture::View view;
    // Device depth is a + b / clip.w. The prototype requires perspective with P[15] = 0.
    float a{}, b{};
};

// The same eye and pose with other depth terms: the clipped native-near pass's camera with the full render's terms is the
// full destination camera of that frame (research/78 "A moving head"). A perspective's Z column is a times its W column
// with b added in the last row (P[10] / P[11] = a, P[14] = b, P[15] = 0), so only that column changes.
inline Camera WithDepthTerms(Camera camera, float a, float b) {
    auto& m = camera.view.tvp;
    for (int row = 0; row < 4; ++row) m[4 * row + 2] = a * m[4 * row + 3];
    m[14] += b;
    camera.a = a;
    camera.b = b;
    return camera;
}

// The camera without its temporal jitter (research/78 "AFW with DLSS"): the jitter adds jitterNdc times the projection's W column
// to its X and Y columns (MevrMetricView::WriteEyeFrustum: P[8] += jx * P[11], P[9] += jy * P[11]), so the translated
// view-projection's X and Y columns carry jitterNdc times its W column. DLSS's output is unjittered: so must its cameras be.
inline Camera Unjittered(Camera camera, float jitterX, float jitterY) {
    auto& m = camera.view.tvp;
    for (int row = 0; row < 4; ++row) {
        m[4 * row + 0] -= jitterX * m[4 * row + 3];
        m[4 * row + 1] -= jitterY * m[4 * row + 3];
    }
    return camera;
}
// Which eye a render was (0 left, 1 right), from where its camera sits against the other eye's camera of the same frame:
// the right eye lies further along the other camera's image x axis. -1 when the origins are under 1 unit (1 cm at the metric
// scale) apart: the same eye twice.
inline int EyeOf(Camera const& render, Camera const& other) {
    float along = 0.0f, apart = 0.0f;
    for (int i = 0; i < 3; ++i) {
        float const d = other.view.preViewTranslation[i] - render.view.preViewTranslation[i];  // render's origin - other's
        along += d * other.view.tvp[4 * i];
        apart += d * d;
    }
    if (!(apart >= 1.0f)) return -1;
    return along > 0.0f ? 1 : 0;
}

struct Depth {
    ID3D11ShaderResourceView* world{};
    ID3D11ShaderResourceView* foreground{};
    float clear{};
};

// The renders behind a colour image that is larger than they are (research/78 "AFW with DLSS": DLSS SR's unjittered output):
// their size, which is also the near layer's, and their temporal jitter in render pixels (positive down).
struct RenderGrid {
    UINT width{}, height{};
    float shiftX{}, shiftY{};
};
struct NearLayer {
    ID3D11Texture2D* colour{};
    Depth depth;
    float range{}; // source geometry at or closer than this range belongs to the native eye renders
    // The near render's own depth terms (its camera's a and b). Given, the native layer is used only through 90% of the range:
    // the near render darkens its last few centimetres against its far plane (research/78 "A moving head"). Zero b: every
    // pixel the near render drew.
    float a{}, b{};
    // research/78 "Effects that write no depth": the near render began on black, so its colour where it drew no geometry is
    // its effects (glows, flames, holograms: translucency writes no depth). Laid over the warped background, and remembered
    // (by tiles) to keep this eye's effects out of the next frame's warp, when this eye is the full one.
    bool effects{};
};

inline constexpr char kWarpShader[] = R"hlsl(
cbuffer Warp : register(b0) {
    row_major float4x4 sourceToDestination, destinationToSource;
    uint2 size;
    float sourceA, sourceB, destinationA, destinationB;
    float foregroundClear;
    uint haveHistory;
    float protectedRange, nativeClear;
    uint reprojectHistory;
    uint debugView;   // research/78 "A moving head": each pixel tinted by where it came from
    float nativeA, nativeB;   // the near render's depth terms; nativeB 0: none given
    float effectFloor;        // research/78 "Effects that write no depth": the black near render's brightest channel below this
    uint nearEffects;         // is no effect; nearEffects: the near render began on black
    // research/78 "AFW with DLSS": the renders' size when the colour is DLSS's larger, unjittered output (else `size`), and
    // the renders' temporal jitter in render pixels (positive down), undone wherever a render-sized image is read.
    uint2 depthSize;
    float2 depthShift;
    row_major float4x4 destinationToHistory, historyToDestination;
};
Texture2D<float4> colour : register(t0);
Texture2D<float> world : register(t1);
Texture2D<float> foreground : register(t2);
Texture2D<float4> historyColour : register(t3);
Texture2D<float> historyDepth : register(t4);
Texture2D<uint> nearest : register(t5);
Texture2D<float4> nativeColour : register(t6);
Texture2D<float> nativeWorld : register(t7);
Texture2D<float> nativeForeground : register(t8);
Texture2D<float> sourceEffects : register(t9);    // the full eye's effect tiles from its last near render, dilated (or none)
Texture2D<float> effectTilesIn : register(t10);   // Dilate's input
RWTexture2D<uint> projected : register(u0);
RWTexture2D<float> storedDepth : register(u1);
RWTexture2D<float4> result : register(u2);
RWTexture2D<float> effectTiles : register(u3);
RWTexture2D<float> effectMask : register(u4);
SamplerState linearClamp : register(s0);

// The render pixel under colour pixel p (the same pixel when the colour is the render's own).
int2 RenderPixel(int2 p) {
    float2 at = (float2(p) + 0.5) * float2(depthSize) / float2(size) + depthShift;
    return clamp(int2(floor(at)), int2(0, 0), int2(depthSize) - 1);
}
float CurrentDepth(int2 p) {
    int2 r = RenderPixel(p);
    float f = foreground[r];
    return abs(f - foregroundClear) > 0.000002 ? f : world[r];
}
float DeviceDepth(float d, float a, float b) {
    // UE clears beyond its infinite projection in some scenes. Keep sky at a finite distance.
    return b < 0 ? min(d, a + b / 1000000) : max(d, a + b / 1000000);
}
float Distance(float depth, float a, float b) {
    return b / (DeviceDepth(depth, a, b) - a);
}
bool SourceNear(float depth) {
    // 80% of the native near layer's range: the warped source and the native layer (used through 90%, Resolve) overlap by a
    // margin instead of meeting at one depth, where a hole (drawn black) ran along every near-far edge.
    return protectedRange > 0 && Distance(depth, sourceA, sourceB) <= protectedRange * 0.8;
}
float4 Tag(float4 value, float3 tint) {
    return debugView ? float4(lerp(value.rgb, tint, 0.55), value.a) : value;
}
float4 Clip(int2 p, float depth) {
    return float4((float2(p) + 0.5) / size * float2(2, -2) + float2(-1, 1), depth, 1);
}
float2 Pixel(float4 clip) {
    return (clip.xy / clip.w * float2(0.5, -0.5) + 0.5) * size;
}
bool Inside(int2 p) {
    return all(p >= 0) && all(p < int2(size));
}

// research/78 "Effects that write no depth" (2026-12-09). Translucency writes no depth, so the full eye's glows, the flames an
// ammo power hangs on the gun and its holograms sit in its colour at the depth of what lies behind them: warped, they landed
// beside where the warped eye's own render drew them, laid flat on the background. The near render starts black (the render
// levers' base pass hook), so what it shows where it drew no geometry is its effects. The warped eye lays them over its warped
// background, and the full eye's pixels its own last near render found effects in (8-pixel tiles, two tiles round them) are
// not warped: history, or an edge, stands in.
static const uint kEffectTile = 8;
// The warp's colour is R8G8B8A8_UNORM holding sRGB-encoded codes (Ready): the floor is a linear brightness, so the brightest
// channel is decoded first. The game's dark blue background, encoded, read 0.1-0.2 and counted whole (the first game run).
float EffectWeight(float3 c) {
    float code = max(c.r, max(c.g, c.b));
    float light = code <= 0.04045 ? code / 12.92 : pow((code + 0.055) / 1.055, 2.4);
    return saturate((light - effectFloor) / max(effectFloor, 0.001));
}
bool NativeDrawn(int2 r) {
    float f = nativeForeground[r];
    float depth = abs(f - nativeClear) > 0.000002 ? f : nativeWorld[r];
    return depth < 0.999998;
}
bool SourceEffect(int2 q) {
    return sourceEffects[uint2(RenderPixel(q)) / kEffectTile] > 0.5;   // none bound: 0
}
float4 WithEffects(int2 p, float4 value) {
    if (!nearEffects || NativeDrawn(RenderPixel(p))) return value;
    float2 uv = ((float2(p) + 0.5) * float2(depthSize) / float2(size) + depthShift) / float2(depthSize);
    float3 e = nativeColour.SampleLevel(linearClamp, uv, 0).rgb;
    float w = EffectWeight(e);
    if (w <= 0) return value;
    value.rgb += e * w * (1 - value.rgb);   // screen: the effect's light over the background, kept below white
    return Tag(value, float3(0, 1, 0));
}

[numthreads(8, 8, 1)]
void Effects(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= depthSize)) return;
    int2 r = int2(id.xy);
    if (NativeDrawn(r) || EffectWeight(nativeColour[r].rgb) <= 0) return;
    effectTiles[id.xy / kEffectTile] = 1;
}

[numthreads(8, 8, 1)]
void Dilate(uint3 id : SV_DispatchThreadID) {
    int2 tiles = int2((depthSize + kEffectTile - 1) / kEffectTile);
    if (any(int2(id.xy) >= tiles)) return;
    float found = 0;
    [unroll] for (int y = -2; y <= 2; ++y) {
        [unroll] for (int x = -2; x <= 2; ++x) {
            found = max(found, effectTilesIn[clamp(int2(id.xy) + int2(x, y), int2(0, 0), tiles - 1)]);
        }
    }
    effectMask[id.xy] = found;
}

[numthreads(8, 8, 1)]
void Project(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    int2 p = int2(id.xy);
    float depth = DeviceDepth(CurrentDepth(p), sourceA, sourceB);
    if (SourceNear(depth)) {
        storedDepth[p] = -1;
        return;
    }
    storedDepth[p] = depth;
    float4 dest = mul(Clip(p, depth), sourceToDestination);
    if (!(dest.w > 0.000001)) return;
    int2 low = int2(floor(Pixel(dest) - 0.5));
    float d = saturate(dest.z / dest.w);
    uint key = asuint(destinationB < 0 ? d : 1 - d);
    [unroll] for (int y = 0; y < 2; ++y) {
        [unroll] for (int x = 0; x < 2; ++x) {
            int2 q = low + int2(x, y);
            if (Inside(q)) InterlockedMin(projected[q], key);
        }
    }
}

float DestinationDepth(uint key) {
    return destinationB < 0 ? asfloat(key) : 1 - asfloat(key);
}
bool SampleCurrent(int2 p, uint key, out float4 value) {
    value = 0;
    if (key == 0xffffffffu) return false;
    float4 src = mul(Clip(p, DestinationDepth(key)), destinationToSource);
    if (!(src.w > 0.000001)) return false;
    int2 q = int2(floor(Pixel(src)));
    if (!Inside(q) || SourceEffect(q)) return false;
    float expected = Distance(src.z / src.w, sourceA, sourceB);
    float depth = CurrentDepth(q);
    if (SourceNear(depth)) return false;
    float actual = Distance(depth, sourceA, sourceB);
    if (!(abs(actual - expected) <= max(1, expected * 0.03))) return false;
    value = colour[q];
    return true;
}

[numthreads(8, 8, 1)]
void Resolve(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    int2 p = int2(id.xy);
    if (protectedRange > 0) {
        int2 r = RenderPixel(p);
        float f = nativeForeground[r];
        float depth = abs(f - nativeClear) > 0.000002 ? f : nativeWorld[r];
        if (depth < 0.999998 && (nativeB == 0 || Distance(depth, nativeA, nativeB) <= protectedRange * 0.9)) {
            // The near render at its own size: filtered, at the unjittered place (the same texel when the sizes agree).
            float2 uv = ((float2(p) + 0.5) * float2(depthSize) / float2(size) + depthShift) / float2(depthSize);
            result[p] = Tag(nativeColour.SampleLevel(linearClamp, uv, 0), float3(0, 0.3, 1));
            return;
        }
    }
    float4 value;
    if (SampleCurrent(p, nearest[p], value)) {
        result[p] = WithEffects(p, value);
        return;
    }
    // Only background may fill a hole from history. The current eye must not see past it.
    if (haveHistory) {
        float d = historyDepth[p];
        int2 historyPixel = p;
        if (reprojectHistory) {
            // Start at background depth. Each gather refines the destination-to-history mapping; the closest round trip
            // within a pixel wins. Two gathers left rows of a near floor unmatched whenever the eye had moved since its
            // history (research/78 "A moving head": the debug view's stripes).
            float estimate = DeviceDepth(destinationA, destinationA, destinationB);
            float bestError = 1.0;
            d = -1;
            [loop] for (int iteration = 0; iteration < 6; ++iteration) {
                float4 old = mul(Clip(p, estimate), destinationToHistory);
                if (!(old.w > 0.000001)) break;
                int2 q = int2(floor(Pixel(old)));
                if (!Inside(q) || historyDepth[q] < 0) break;
                float4 now = mul(Clip(q, historyDepth[q]), historyToDestination);
                if (!(now.w > 0.000001)) break;
                estimate = now.z / now.w;
                float2 miss = abs(Pixel(now) - (float2(p) + 0.5));
                float error = max(miss.x, miss.y);
                if (error <= bestError) {
                    bestError = error;
                    historyPixel = q;
                    d = estimate;
                    if (error <= 0.5) break;
                }
            }
        }
        float4 src = mul(Clip(p, d), destinationToSource);
        if (d >= 0 && Distance(d, destinationA, destinationB) > 100 && src.w > 0.000001) {
            int2 q = int2(floor(Pixel(src)));
            float expected = Distance(src.z / src.w, sourceA, sourceB);
            // The full eye's effects are not warped: history shows this eye's own (orange in the debug view).
            bool effect = Inside(q) && SourceEffect(q);
            if (!Inside(q) || effect || Distance(CurrentDepth(q), sourceA, sourceB) < expected * 0.97) {
                result[p] = Tag(historyColour[historyPixel], effect ? float3(1, 0.5, 0) : float3(1, 0, 0));
                return;
            }
        }
    }
    // A new background strip can be invisible in both inputs. Extend the farther visible edge, across and then up and down
    // (a horizontal near-far edge has no sample beside it).
    uint farthest = 0;
    bool found = false;
    float4 background = SourceNear(CurrentDepth(p)) ? float4(0, 0, 0, 1) : colour[p];
    [loop] for (int step = 1; step <= 96; step *= 2) {
        [unroll] for (int side = 0; side < 4; ++side) {
            int2 offset = side == 0 ? int2(-step, 0) : side == 1 ? int2(step, 0) : side == 2 ? int2(0, -step) : int2(0, step);
            int2 q = clamp(p + offset, int2(0, 0), int2(size) - 1);
            uint key = nearest[q];
            if (key >= farthest && SampleCurrent(q, key, value)) {
                farthest = key;
                background = value;
                found = true;
            }
        }
    }
    result[p] = WithEffects(p, Tag(background, found ? float3(1, 1, 0) : float3(1, 0, 1)));
}
)hlsl";

#ifdef MEVR_AFW_PRECOMPILED
#include "AfwShaderBytes.hpp"
#endif

class Warp {
public:
    bool Ready(ID3D11DeviceContext* context, D3D11_TEXTURE2D_DESC const& desc) {
        return desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM && desc.SampleDesc.Count == 1 && Prepare(context, desc);
    }

    // Render-thread only. Only actual engine color/depth is saved in history.
    ID3D11Texture2D* Run(ID3D11DeviceContext* context, ID3D11Texture2D* fresh, Depth const& depth,
                         Camera const& source, Camera const& destination, int eye, bool contiguous,
                         NearLayer const* nearLayer = nullptr, bool reprojectHistory = false,
                         char const** failure = nullptr, RenderGrid const* grid = nullptr) {
        using namespace DirectX;
        auto reject = [failure](char const* reason) -> ID3D11Texture2D* {
            if (failure) *failure = reason;
            return nullptr;
        };
        if (!fresh || !depth.world || !depth.foreground) return reject("warp-source-input");
        D3D11_TEXTURE2D_DESC desc{};
        fresh->GetDesc(&desc);
        if (!Ready(context, desc)) return reject("warp-resources");
        if (grid && (!grid->width || !grid->height || grid->width > desc.Width || grid->height > desc.Height))
            return reject("warp-render-grid");
        if (nearLayer) {
            if (!nearLayer->colour || !nearLayer->depth.world || !nearLayer->depth.foreground)
                return reject("warp-near-input");
            D3D11_TEXTURE2D_DESC nearDesc{};
            nearLayer->colour->GetDesc(&nearDesc);
            if (nearDesc.Format != desc.Format || nearDesc.SampleDesc.Count != 1 ||
                nearDesc.Width != (grid ? grid->width : desc.Width) || nearDesc.Height != (grid ? grid->height : desc.Height))
                return reject("warp-near-shape");
            if ((!near_.texture || nearWidth_ != nearDesc.Width || nearHeight_ != nearDesc.Height) &&
                !Create(nearDesc, desc.Format, true, false, near_))
                return reject("warp-near-resource");
            nearWidth_ = nearDesc.Width;
            nearHeight_ = nearDesc.Height;
        }

        XMMATRIX const a = Matrix(source.view), b = Matrix(destination.view);
        XMVECTOR da, db;
        XMMATRIX const inverseA = XMMatrixInverse(&da, a), inverseB = XMMatrixInverse(&db, b);
        if (!std::isfinite(XMVectorGetX(da)) || !std::isfinite(XMVectorGetX(db)) ||
            std::abs(XMVectorGetX(da)) < 1e-8f || std::abs(XMVectorGetX(db)) < 1e-8f) return reject("warp-camera-inverse");

        Parameters params{};
        auto const& from = source.view.preViewTranslation;
        auto const& to = destination.view.preViewTranslation;
        XMMATRIX const delta = XMMatrixTranslation(to[0] - from[0], to[1] - from[1], to[2] - from[2]);
        XMMATRIX const reverse = XMMatrixTranslation(from[0] - to[0], from[1] - to[1], from[2] - to[2]);
        XMStoreFloat4x4(&params.sourceToDestination, inverseA * delta * b);
        XMStoreFloat4x4(&params.destinationToSource, inverseB * reverse * a);
        params.width = desc.Width;
        params.height = desc.Height;
        params.depthWidth = grid ? grid->width : desc.Width;
        params.depthHeight = grid ? grid->height : desc.Height;
        params.depthShiftX = grid ? grid->shiftX : 0.0f;
        params.depthShiftY = grid ? grid->shiftY : 0.0f;
        params.sourceA = source.a;
        params.sourceB = source.b;
        params.destinationA = destination.a;
        params.destinationB = destination.b;
        params.foregroundClear = depth.clear;
        params.debugView = debugView_ ? 1u : 0u;
        params.haveHistory = contiguous && valid_[1 - eye] ? 1u : 0u;
        if (reprojectHistory && params.haveHistory) {
            auto const& old = historyCamera_[1-eye].view;
            auto const& historic = old.preViewTranslation;
            XMMATRIX const previous = Matrix(old);
            XMVECTOR det;
            XMMATRIX const inversePrevious = XMMatrixInverse(&det, previous);
            if (!std::isfinite(XMVectorGetX(det)) || std::abs(XMVectorGetX(det)) < 1e-8f)
                return reject("warp-history-inverse");
            XMMATRIX const toPrevious = XMMatrixTranslation(historic[0]-to[0], historic[1]-to[1], historic[2]-to[2]);
            XMMATRIX const fromPrevious = XMMatrixTranslation(to[0]-historic[0], to[1]-historic[1], to[2]-historic[2]);
            XMStoreFloat4x4(&params.destinationToHistory, inverseB * toPrevious * previous);
            XMStoreFloat4x4(&params.historyToDestination, inversePrevious * fromPrevious * b);
            params.reprojectHistory = 1;
        }
        // research/78 "Effects that write no depth": the near render's effects need its tiles, at the renders' size.
        UINT const renderWidth = grid ? grid->width : desc.Width, renderHeight = grid ? grid->height : desc.Height;
        bool const effects = nearLayer && nearLayer->effects && PrepareEffects(renderWidth, renderHeight);
        if (nearLayer) {
            params.protectedRange = nearLayer->range;
            params.nativeClear = nearLayer->depth.clear;
            params.nativeA = nearLayer->a;
            params.nativeB = nearLayer->b;
            params.effectFloor = effectFloor_;
            params.nearEffects = effects ? 1u : 0u;
            context->CopyResource(near_.texture.Get(), nearLayer->colour);
        }
        context->UpdateSubresource(constants_.Get(), 0, nullptr, &params, 0, 0);
        context->CopyResource(colour_[eye].texture.Get(), fresh);
        State restore(context);
        UINT const clear[] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
        context->ClearUnorderedAccessViewUint(projected_.write.Get(), clear);
        auto* constants = constants_.Get();
        context->CSSetConstantBuffers(0, 1, &constants);
        auto* sampler = linear_.Get();
        context->CSSetSamplers(0, 1, &sampler);
        // The full eye's effect tiles, found by its own near render last frame (when it was the warped eye).
        bool const sourceEffects = contiguous && effectValid_[eye] && effectsWidth_ == renderWidth &&
            effectsHeight_ == renderHeight;
        ID3D11ShaderResourceView* inputs[] = {colour_[eye].read.Get(), depth.world, depth.foreground,
            colour_[1 - eye].read.Get(), depth_[1 - eye].read.Get(), nullptr, nearLayer ? near_.read.Get() : nullptr,
            nearLayer ? nearLayer->depth.world : nullptr, nearLayer ? nearLayer->depth.foreground : nullptr,
            sourceEffects ? effectMask_[eye].read.Get() : nullptr, nullptr};
        context->CSSetShaderResources(0, kInputs, inputs);
        ID3D11UnorderedAccessView* outputs[kOutputs] = {projected_.write.Get(), depth_[eye].write.Get()};
        context->CSSetUnorderedAccessViews(0, kOutputs, outputs, nullptr);
        context->CSSetShader(project_.Get(), nullptr, 0);
        context->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);

        outputs[0] = outputs[1] = nullptr;
        outputs[2] = result_.write.Get();
        context->CSSetUnorderedAccessViews(0, kOutputs, outputs, nullptr);
        inputs[5] = projected_.read.Get();
        context->CSSetShaderResources(5, 1, &inputs[5]);
        context->CSSetShader(resolve_.Get(), nullptr, 0);
        context->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);

        // This eye's effect tiles, for the frame it is the full eye: tiles with an effect pixel, then two tiles round them.
        if (effects) {
            float const zero[4] = {};
            context->ClearUnorderedAccessViewFloat(effectTiles_.write.Get(), zero);
            outputs[2] = nullptr;
            outputs[3] = effectTiles_.write.Get();
            context->CSSetUnorderedAccessViews(0, kOutputs, outputs, nullptr);
            context->CSSetShader(effects_.Get(), nullptr, 0);
            context->Dispatch((renderWidth + 7) / 8, (renderHeight + 7) / 8, 1);
            outputs[3] = nullptr;
            outputs[4] = effectMask_[1 - eye].write.Get();
            context->CSSetUnorderedAccessViews(0, kOutputs, outputs, nullptr);
            inputs[10] = effectTiles_.read.Get();
            context->CSSetShaderResources(10, 1, &inputs[10]);
            context->CSSetShader(dilate_.Get(), nullptr, 0);
            context->Dispatch((TileCount(renderWidth) + 7) / 8, (TileCount(renderHeight) + 7) / 8, 1);
        }
        effectValid_[1 - eye] = effects;
        historyCamera_[eye] = source;
        valid_[eye] = true;
        return result_.texture.Get();
    }

    void ResetHistory() { valid_[0] = valid_[1] = false; effectValid_[0] = effectValid_[1] = false; }
    void SetDebugView(bool on) { debugView_ = on; }
    // research/78 "Effects that write no depth": the black near render's brightest channel, as linear light (0..1), at and below
    // which a pixel is no effect; twice it, the effect counts whole. ME2's near render: background under 0.05, effects mostly
    // above 0.1 (2026-12-09).
    void SetEffectFloor(float floor) { effectFloor_ = floor; }

private:
    static UINT TileCount(UINT pixels) { return (pixels + 7) / 8; }   // kEffectTile

    bool PrepareEffects(UINT width, UINT height) {
        if (effectTiles_.texture && effectsWidth_ == width && effectsHeight_ == height) return true;
        effectsWidth_ = effectsHeight_ = 0;
        effectValid_[0] = effectValid_[1] = false;
        D3D11_TEXTURE2D_DESC tiles{};
        tiles.Width = TileCount(width);
        tiles.Height = TileCount(height);
        if (!Create(tiles, DXGI_FORMAT_R32_FLOAT, true, true, effectTiles_) ||
            !Create(tiles, DXGI_FORMAT_R32_FLOAT, true, true, effectMask_[0]) ||
            !Create(tiles, DXGI_FORMAT_R32_FLOAT, true, true, effectMask_[1])) return false;
        effectsWidth_ = width;
        effectsHeight_ = height;
        return true;
    }

    bool debugView_ = false;
    float effectFloor_ = 0.06f;
    static constexpr UINT kInputs = 11;
    static constexpr UINT kOutputs = 5;
    struct Parameters {
        DirectX::XMFLOAT4X4 sourceToDestination, destinationToSource;
        UINT width, height;
        float sourceA, sourceB, destinationA, destinationB, foregroundClear;
        UINT haveHistory;
        float protectedRange, nativeClear;
        UINT reprojectHistory;
        UINT debugView;
        float nativeA, nativeB, effectFloor;
        UINT nearEffects;
        UINT depthWidth, depthHeight;
        float depthShiftX, depthShiftY;
        DirectX::XMFLOAT4X4 destinationToHistory, historyToDestination;
    };
    static_assert(sizeof(Parameters) % 16 == 0);

    struct Texture {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> read;
        ComPtr<ID3D11UnorderedAccessView> write;
    };

    struct State {
        explicit State(ID3D11DeviceContext* c) : context(c) {
            context->CSGetShader(&shader, classes, &classCount);
            context->CSGetConstantBuffers(0, 1, &constants);
            context->CSGetShaderResources(0, kInputs, inputs);
            context->CSGetUnorderedAccessViews(0, kOutputs, outputs);
            context->CSGetSamplers(0, 1, &sampler);
        }
        ~State() {
            ID3D11ShaderResourceView* empty[kInputs]{};
            context->CSSetShaderResources(0, kInputs, empty);
            context->CSSetUnorderedAccessViews(0, kOutputs, outputs, nullptr);
            context->CSSetShaderResources(0, kInputs, inputs);
            context->CSSetConstantBuffers(0, 1, &constants);
            context->CSSetShader(shader, classes, classCount);
            context->CSSetSamplers(0, 1, &sampler);
            if (sampler) sampler->Release();
            for (auto* p : inputs) if (p) p->Release();
            for (auto* p : outputs) if (p) p->Release();
            for (UINT i = 0; i < classCount; ++i) if (classes[i]) classes[i]->Release();
            if (shader) shader->Release();
            if (constants) constants->Release();
        }
        ID3D11DeviceContext* context;
        ID3D11ComputeShader* shader{};
        ID3D11ClassInstance* classes[D3D11_SHADER_MAX_INTERFACES]{};
        UINT classCount{D3D11_SHADER_MAX_INTERFACES};
        ID3D11Buffer* constants{};
        ID3D11ShaderResourceView* inputs[kInputs]{};
        ID3D11UnorderedAccessView* outputs[kOutputs]{};
        ID3D11SamplerState* sampler{};
    };

    static DirectX::XMMATRIX Matrix(vr::motion_capture::View const& view) {
        DirectX::XMFLOAT4X4 rows;
        std::memcpy(&rows, view.tvp.data(), sizeof(rows));
        return DirectX::XMLoadFloat4x4(&rows);
    }

    bool Prepare(ID3D11DeviceContext* context, D3D11_TEXTURE2D_DESC const& size) {
        ComPtr<ID3D11Device> device;
        context->GetDevice(&device);
        if (device.Get() != device_.Get()) {
            // A new device: every resource anew, the settings kept (a debug view set before the first warp was wiped here).
            bool const debugView = debugView_;
            float const effectFloor = effectFloor_;
            *this = {};
            debugView_ = debugView;
            effectFloor_ = effectFloor;
            device_ = device;
            D3D11_BUFFER_DESC d{};
            d.ByteWidth = sizeof(Parameters);
            d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            D3D11_SAMPLER_DESC linear{};
            linear.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            linear.AddressU = linear.AddressV = linear.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            linear.MaxLOD = D3D11_FLOAT32_MAX;
            if (FAILED(device->CreateBuffer(&d, nullptr, &constants_)) || FAILED(device->CreateSamplerState(&linear, &linear_)) ||
                !Compile("Project", project_) || !Compile("Resolve", resolve_) || !Compile("Effects", effects_) ||
                !Compile("Dilate", dilate_)) return false;
        }
        if (!constants_ || !linear_ || !project_ || !resolve_ || !effects_ || !dilate_) return false;
        if (width_ == size.Width && height_ == size.Height) return true;
        width_ = height_ = 0;
        near_ = {};
        nearWidth_ = nearHeight_ = 0;
        ResetHistory();
        for (auto& eye : colour_) if (!Create(size, size.Format, true, false, eye)) return false;
        for (auto& eye : depth_) if (!Create(size, DXGI_FORMAT_R32_FLOAT, true, true, eye)) return false;
        if (!Create(size, DXGI_FORMAT_R32_UINT, true, true, projected_) ||
            !Create(size, size.Format, false, true, result_)) return false;
        width_ = size.Width;
        height_ = size.Height;
        return true;
    }

    bool Compile(char const* entry, ComPtr<ID3D11ComputeShader>& shader) {
#ifdef MEVR_AFW_PRECOMPILED
        struct Baked { char const* entry; unsigned char const* bytes; std::size_t size; };
        Baked const baked[] = {{"Project", kAfwProject, sizeof(kAfwProject)}, {"Resolve", kAfwResolve, sizeof(kAfwResolve)},
                               {"Effects", kAfwEffects, sizeof(kAfwEffects)}, {"Dilate", kAfwDilate, sizeof(kAfwDilate)}};
        for (Baked const& b : baked) {
            if (std::strcmp(entry, b.entry) == 0) return SUCCEEDED(device_->CreateComputeShader(b.bytes, b.size, nullptr, &shader));
        }
        return false;
#else
        ComPtr<ID3DBlob> code, errors;
        HRESULT const hr = D3DCompile(kWarpShader, sizeof(kWarpShader) - 1, "AlternateEyeWarp", nullptr, nullptr,
                                      entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (FAILED(hr) && errors) OutputDebugStringA(static_cast<char const*>(errors->GetBufferPointer()));
        return SUCCEEDED(hr) && SUCCEEDED(device_->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(),
                                                                       nullptr, &shader));
#endif
    }

    bool Create(D3D11_TEXTURE2D_DESC const& size, DXGI_FORMAT format, bool read, bool write, Texture& target) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = size.Width;
        d.Height = size.Height;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = format;
        d.BindFlags = (read ? D3D11_BIND_SHADER_RESOURCE : 0) | (write ? D3D11_BIND_UNORDERED_ACCESS : 0);
        target = {};
        return SUCCEEDED(device_->CreateTexture2D(&d, nullptr, &target.texture)) &&
            (!read || SUCCEEDED(device_->CreateShaderResourceView(target.texture.Get(), nullptr, &target.read))) &&
            (!write || SUCCEEDED(device_->CreateUnorderedAccessView(target.texture.Get(), nullptr, &target.write)));
    }

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11Buffer> constants_;
    ComPtr<ID3D11SamplerState> linear_;
    ComPtr<ID3D11ComputeShader> project_, resolve_, effects_, dilate_;
    Texture colour_[2], depth_[2], projected_, result_, near_;
    UINT nearWidth_{}, nearHeight_{};
    Texture effectTiles_, effectMask_[2];   // research/78 "Effects that write no depth": per eye, from its last near render
    UINT effectsWidth_{}, effectsHeight_{};
    bool effectValid_[2]{};
    Camera historyCamera_[2]{};
    bool valid_[2]{};
    UINT width_{}, height_{};
};

} // namespace mevr::d3d11::alternate_eye
