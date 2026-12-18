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

// Convert a near-clipped device depth to full-range device depth (both UE3 forward-Z: depth = a + b / dist).
inline float ConvertNearToFullDeviceDepth(float nearDepth, float nearA, float nearB, float fullA, float fullB) noexcept {
    float const clamped = nearB < 0.0f ? (nearDepth < nearA + nearB / 1000000.0f ? nearDepth : nearA + nearB / 1000000.0f)
                                       : (nearDepth > nearA + nearB / 1000000.0f ? nearDepth : nearA + nearB / 1000000.0f);
    float const dist = nearB / (clamped - nearA);
    float const safeDist = dist > 0.001f ? dist : 0.001f;
    float const full = fullA + fullB / safeDist;
    return full < 0.0f ? 0.0f : (full > 1.0f ? 1.0f : full);
}

inline bool CompatibleHistory(Camera const& previous, Camera const& current) noexcept {
    if (previous.a != current.a || previous.b != current.b) return false;
    auto const& a = previous.view.tvp;
    auto const& b = current.view.tvp;
    auto dot = [](auto const& u, int x, auto const& v, int y) {
        return u[x] * v[y] + u[x + 4] * v[y + 4] + u[x + 8] * v[y + 8];
    };
    constexpr float cutCosine = 0.9848f;  // 10 degrees in one pair
    const float forwardAgreement = dot(a, 3, b, 3);
    if (!(forwardAgreement >= cutCosine)) return false;
    for (int axis : {0, 1}) {
        const float length = dot(a, axis, a, axis);
        const float offset = dot(a, axis, a, 3);
        const float currentOffset = dot(b, axis, b, 3);
        if (!(std::abs(length - dot(b, axis, b, axis)) <= 0.001f &&
              std::abs(offset - currentOffset) <= 0.001f)) return false;
        const float agreement = dot(a, axis, b, axis) - offset * dot(a, 3, b, axis) -
            currentOffset * dot(a, axis, b, 3) + offset * currentOffset * forwardAgreement;
        if (!(agreement >= cutCosine * (length - offset * offset))) return false;
    }
    float distanceSquared = 0.0f;
    for (std::size_t i = 0; i < current.view.preViewTranslation.size(); ++i) {
        const float delta = current.view.preViewTranslation[i] - previous.view.preViewTranslation[i];
        distanceSquared += delta * delta;
    }
    return distanceSquared <= 25.0f * 25.0f;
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
    uint2 viewOrigin;
    uint2 sourceOrigin;
    uint linearColour;
    uint3 _padOrigin;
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
    int2 r = RenderPixel(p) + int2(sourceOrigin);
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
    float light = linearColour != 0 ? code : (code <= 0.04045 ? code / 12.92 : pow((code + 0.055) / 1.055, 2.4));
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
    value.rgb += linearColour != 0 ? (e * w) : (e * w * saturate(1 - value.rgb));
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
bool SampleCurrentWithDepth(int2 p, uint key, out float4 value, out float outSrcDepth) {
    value = 0;
    outSrcDepth = 1.0;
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
    outSrcDepth = depth;
    return true;
}
bool SampleCurrent(int2 p, uint key, out float4 value) {
    float unusedDepth;
    return SampleCurrentWithDepth(p, key, value, unusedDepth);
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

// In-engine pre-translucency HDR opaque warp: writes linear HDR SceneColor (SV_Target0) and unified full-range
// D24S8 depth (SV_Depth, StencilEnable=FALSE) directly into Pass 1 before RenderFog/RenderDistortion/RenderTranslucency.
struct FullscreenOut {
    float4 pos : SV_Position;
};
FullscreenOut FullscreenVS(uint vid : SV_VertexID) {
    FullscreenOut o;
    float2 uv = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}
struct HdrDepthOut {
    float4 colour : SV_Target0;
    float depth : SV_Depth;
};
HdrDepthOut ResolveHdrAndDepthPS(FullscreenOut input) {
    HdrDepthOut o;
    int2 screenPos = int2(input.pos.xy);
    int2 p = screenPos - int2(viewOrigin);
    if (protectedRange > 0) {
        float depth = nativeWorld[screenPos];
        if (depth < 0.999998) {
            float dist = Distance(depth, nativeA, nativeB);
            if (nativeB == 0 || dist <= protectedRange * 0.9) {
                o.colour = Tag(nativeColour[p], float3(0, 0.3, 1));
                o.depth = saturate(destinationA + destinationB / max(dist, 0.001));
                return o;
            }
        }
    }
    float4 value;
    float srcDepth;
    uint key = nearest[p];
    if (SampleCurrentWithDepth(p, key, value, srcDepth)) {
        o.colour = value;
        o.depth = srcDepth >= 0.999998 ? 1.0 : saturate(DestinationDepth(key));
        return o;
    }
    if (haveHistory) {
        float d = historyDepth[p];
        int2 historyPixel = p;
        if (reprojectHistory) {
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
            if (!Inside(q) || Distance(CurrentDepth(q), sourceA, sourceB) < expected * 0.97) {
                o.colour = Tag(historyColour[historyPixel], float3(1, 0, 0));
                o.depth = saturate(d);
                return o;
            }
        }
    }
    uint farthest = 0;
    bool found = false;
    float foundSrcDepth = 1.0;
    float4 background = SourceNear(CurrentDepth(p)) ? float4(0, 0, 0, 1) : colour[p];
    [loop] for (int step = 1; step <= 96; step *= 2) {
        [unroll] for (int side = 0; side < 4; ++side) {
            int2 offset = side == 0 ? int2(-step, 0) : side == 1 ? int2(step, 0) : side == 2 ? int2(0, -step) : int2(0, step);
            int2 q = clamp(p + offset, int2(0, 0), int2(size) - 1);
            uint qKey = nearest[q];
            float qSrcDepth;
            if (qKey >= farthest && SampleCurrentWithDepth(q, qKey, value, qSrcDepth)) {
                farthest = qKey;
                background = value;
                foundSrcDepth = qSrcDepth;
                found = true;
            }
        }
    }
    o.colour = Tag(background, found ? float3(1, 1, 0) : float3(1, 0, 1));
    o.depth = found ? (foundSrcDepth >= 0.999998 ? 1.0 : saturate(DestinationDepth(farthest)))
                    : (SourceNear(CurrentDepth(p)) ? 1.0 : saturate(CurrentDepth(p)));
    return o;
}
)hlsl";

#ifdef MEVR_AFW_PRECOMPILED
#include "AfwShaderBytes.hpp"
#endif

class Warp {
public:
    bool Ready(ID3D11DeviceContext* context, D3D11_TEXTURE2D_DESC const& desc) {
        if (context == nullptr || desc.SampleDesc.Count != 1) return false;
        bool const knownFormat = desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM ||
            desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
            desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM ||
            desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
        if (!knownFormat) return false;
        if (desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM) {
            ComPtr<ID3D11Device> dev;
            context->GetDevice(&dev);
            UINT sup = 0;
            constexpr UINT need = D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_LOAD |
                                  D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW;
            D3D11_FEATURE_DATA_FORMAT_SUPPORT2 sup2{desc.Format, 0};
            if (!dev || FAILED(dev->CheckFormatSupport(desc.Format, &sup)) || (sup & need) != need ||
                FAILED(dev->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &sup2, sizeof(sup2))) ||
                (sup2.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_UAV_TYPED_STORE) == 0) {
                return false;
            }
        }
        return Prepare(context, desc);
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
        params.linearColour = (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) ? 1u : 0u;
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
        UINT viewOriginX, viewOriginY;
        UINT sourceOriginX, sourceOriginY;
        UINT linearColour;
        UINT padOrigin[3];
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
        if (width_ == size.Width && height_ == size.Height && format_ == size.Format) return true;
        width_ = height_ = 0;
        format_ = DXGI_FORMAT_UNKNOWN;
        near_ = {};
        nearWidth_ = nearHeight_ = 0;
        ResetHistory();
        for (auto& eye : colour_) if (!Create(size, size.Format, true, false, eye)) return false;
        for (auto& eye : depth_) if (!Create(size, DXGI_FORMAT_R32_FLOAT, true, true, eye)) return false;
        if (!Create(size, DXGI_FORMAT_R32_UINT, true, true, projected_) ||
            !Create(size, size.Format, false, true, result_)) return false;
        width_ = size.Width;
        height_ = size.Height;
        format_ = size.Format;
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
    DXGI_FORMAT format_{DXGI_FORMAT_UNKNOWN};
};

// In-engine pre-translucency HDR opaque warp: captures Pass 0's pure-opaque linear HDR SceneColor (R16G16B16A16_FLOAT)
// and D24S8 SceneDepth before RenderFog, then inside Pass 1 before RenderFog/RenderDistortion/RenderTranslucency writes
// the warped opaque HDR colour (SV_Target0) and unified full-range depth (SV_Depth, StencilEnable=FALSE) directly into
// the engine's SceneColor and SceneDepth textures so UE3 renders all translucency and distortion natively for both eyes.
class HdrOpaqueWarp {
public:
    bool CapturePass0(ID3D11DeviceContext* context, ID3D11Texture2D* sceneColor, ID3D11Texture2D* sceneDepth,
                      UINT viewWidth, UINT viewHeight, UINT viewX = 0, UINT viewY = 0) {
        if (!context || !sceneColor || !sceneDepth || !viewWidth || !viewHeight) return false;
        D3D11_TEXTURE2D_DESC cDesc{}, dDesc{};
        sceneColor->GetDesc(&cDesc);
        sceneDepth->GetDesc(&dDesc);
        if (cDesc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT || cDesc.SampleDesc.Count != 1 || dDesc.SampleDesc.Count != 1)
            return false;
        if (viewX > cDesc.Width || viewWidth > cDesc.Width - viewX ||
            viewY > cDesc.Height || viewHeight > cDesc.Height - viewY ||
            viewX > dDesc.Width || viewWidth > dDesc.Width - viewX ||
            viewY > dDesc.Height || viewHeight > dDesc.Height - viewY)
            return false;
        if (!Prepare(context, cDesc, dDesc, viewWidth, viewHeight)) return false;
        D3D11_BOX const box{viewX, viewY, 0, viewX + viewWidth, viewY + viewHeight, 1};
        context->CopySubresourceRegion(pass0Color_.texture.Get(), 0, 0, 0, 0, sceneColor, 0, &box);
        // D3D11 forbids non-null pSrcBox on depth-stencil formats (D24S8): copy full depth and index via sourceOrigin.
        context->CopyResource(pass0Depth_.texture.Get(), sceneDepth);
        pass0ViewX_ = viewX;
        pass0ViewY_ = viewY;
        return true;
    }

    bool InjectPass1(ID3D11DeviceContext* context, ID3D11Texture2D* engineSceneColor, ID3D11Texture2D* engineSceneDepth,
                     Camera const& source, Camera const& destination, float nearRange, float nearA, float nearB,
                     int eye, bool useHistory, bool debugView, UINT viewX, UINT viewY, UINT viewWidth, UINT viewHeight,
                     char const** failure = nullptr) {
        using namespace DirectX;
        auto reject = [failure](char const* reason) -> bool {
            if (failure) *failure = reason;
            return false;
        };
        if (!context || !engineSceneColor || !engineSceneDepth || (eye != 0 && eye != 1)) return reject("hdr-input");
        D3D11_TEXTURE2D_DESC cDesc{}, dDesc{};
        engineSceneColor->GetDesc(&cDesc);
        engineSceneDepth->GetDesc(&dDesc);
        if (cDesc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT || cDesc.SampleDesc.Count != 1 || dDesc.SampleDesc.Count != 1)
            return reject("hdr-format");
        if (dDesc.Width != depthW_ || dDesc.Height != depthH_ || viewWidth != viewW_ || viewHeight != viewH_ ||
            viewX > cDesc.Width || viewWidth > cDesc.Width - viewX ||
            viewY > cDesc.Height || viewHeight > cDesc.Height - viewY ||
            viewX > dDesc.Width || viewWidth > dDesc.Width - viewX ||
            viewY > dDesc.Height || viewHeight > dDesc.Height - viewY)
            return reject("hdr-size-mismatch");
        if (!EnsureEngineViews(engineSceneColor, cDesc.Format, engineSceneDepth, dDesc.Format))
            return reject("hdr-engine-views");

        XMMATRIX const a = Matrix(source.view), b = Matrix(destination.view);
        XMVECTOR da, db;
        XMMATRIX const inverseA = XMMatrixInverse(&da, a), inverseB = XMMatrixInverse(&db, b);
        if (!std::isfinite(XMVectorGetX(da)) || !std::isfinite(XMVectorGetX(db)) ||
            std::abs(XMVectorGetX(da)) < 1e-8f || std::abs(XMVectorGetX(db)) < 1e-8f)
            return reject("hdr-camera-inverse");

        Parameters params{};
        auto const& from = source.view.preViewTranslation;
        auto const& to = destination.view.preViewTranslation;
        XMMATRIX const delta = XMMatrixTranslation(to[0] - from[0], to[1] - from[1], to[2] - from[2]);
        XMMATRIX const reverse = XMMatrixTranslation(from[0] - to[0], from[1] - to[1], from[2] - to[2]);
        XMStoreFloat4x4(&params.sourceToDestination, inverseA * delta * b);
        XMStoreFloat4x4(&params.destinationToSource, inverseB * reverse * a);
        params.width = viewW_;
        params.height = viewH_;
        params.depthWidth = viewW_;
        params.depthHeight = viewH_;
        params.viewOriginX = viewX;
        params.viewOriginY = viewY;
        params.sourceOriginX = pass0ViewX_;
        params.sourceOriginY = pass0ViewY_;
        params.linearColour = 1u;
        params.sourceA = source.a;
        params.sourceB = source.b;
        params.destinationA = destination.a;
        params.destinationB = destination.b;
        params.foregroundClear = 1.0f;
        params.protectedRange = nearRange;
        params.nativeClear = 1.0f;
        params.nativeA = nearA;
        params.nativeB = nearB;
        params.debugView = debugView ? 1u : 0u;
        params.haveHistory = useHistory && valid_[1 - eye] ? 1u : 0u;
        if (params.haveHistory) {
            auto const& old = historyCamera_[1 - eye].view;
            auto const& historic = old.preViewTranslation;
            XMMATRIX const previous = Matrix(old);
            XMVECTOR det;
            XMMATRIX const inversePrevious = XMMatrixInverse(&det, previous);
            if (!std::isfinite(XMVectorGetX(det)) || std::abs(XMVectorGetX(det)) < 1e-8f) {
                params.haveHistory = 0u;
            } else {
                XMMATRIX const toPrevious = XMMatrixTranslation(historic[0] - to[0], historic[1] - to[1], historic[2] - to[2]);
                XMMATRIX const fromPrevious = XMMatrixTranslation(to[0] - historic[0], to[1] - historic[1], to[2] - historic[2]);
                XMStoreFloat4x4(&params.destinationToHistory, inverseB * toPrevious * previous);
                XMStoreFloat4x4(&params.historyToDestination, inversePrevious * fromPrevious * b);
                params.reprojectHistory = 1u;
            }
        }

        // Copy Pass 1's active viewport color (boxed) and full depth (D3D11 depth-stencil requires full subresource copy).
        D3D11_BOX const box{viewX, viewY, 0, viewX + viewWidth, viewY + viewHeight, 1};
        context->CopySubresourceRegion(nearColor_.texture.Get(), 0, 0, 0, 0, engineSceneColor, 0, &box);
        context->CopyResource(nearDepth_.texture.Get(), engineSceneDepth);
        context->CopyResource(historyColor_[eye].texture.Get(), pass0Color_.texture.Get());
        context->UpdateSubresource(constants_.Get(), 0, nullptr, &params, 0, 0);

        FullState restore(context);
        // Unbind engine targets before CS/PS SRV reads to avoid any D3D11 resource hazard.
        ID3D11RenderTargetView* nullRtv = nullptr;
        context->OMSetRenderTargets(1, &nullRtv, nullptr);

        UINT const clear[] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
        context->ClearUnorderedAccessViewUint(projected_.write.Get(), clear);
        auto* constants = constants_.Get();
        context->CSSetConstantBuffers(0, 1, &constants);
        ID3D11ShaderResourceView* csInputs[kInputs] = {
            historyColor_[eye].read.Get(), pass0Depth_.read.Get(), pass0Depth_.read.Get(),
            historyColor_[1 - eye].read.Get(), historyDepth_[1 - eye].read.Get(), nullptr,
            nearColor_.read.Get(), nearDepth_.read.Get(), nearDepth_.read.Get(), nullptr, nullptr
        };
        context->CSSetShaderResources(0, kInputs, csInputs);
        ID3D11UnorderedAccessView* csOutputs[2] = {projected_.write.Get(), historyDepth_[eye].write.Get()};
        context->CSSetUnorderedAccessViews(0, 2, csOutputs, nullptr);
        context->CSSetShader(project_.Get(), nullptr, 0);
        context->Dispatch((viewW_ + 7) / 8, (viewH_ + 7) / 8, 1);

        ID3D11UnorderedAccessView* nullUavs[2] = {};
        context->CSSetUnorderedAccessViews(0, 2, nullUavs, nullptr);
        ID3D11ShaderResourceView* nullSrvs[kInputs] = {};
        context->CSSetShaderResources(0, kInputs, nullSrvs);

        // Fullscreen PS writes SV_Target0 (engine SceneColor) and SV_Depth (engine SceneDepth, stencil untouched).
        ID3D11RenderTargetView* outRtv = engineColorRtv_.Get();
        context->OMSetRenderTargets(1, &outRtv, engineDepthDsv_.Get());
        float const blendFactor[4] = {0.f, 0.f, 0.f, 0.f};
        context->OMSetBlendState(blend_.Get(), blendFactor, 0xffffffffu);
        context->OMSetDepthStencilState(depthWriteOnly_.Get(), 0);
        context->RSSetState(raster_.Get());
        D3D11_VIEWPORT vp{static_cast<float>(viewX), static_cast<float>(viewY),
                          static_cast<float>(viewW_), static_cast<float>(viewH_), 0.0f, 1.0f};
        context->RSSetViewports(1, &vp);
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->GSSetShader(nullptr, nullptr, 0);
        context->HSSetShader(nullptr, nullptr, 0);
        context->DSSetShader(nullptr, nullptr, 0);
        context->VSSetShader(fullscreenVs_.Get(), nullptr, 0);
        context->PSSetShader(resolvePs_.Get(), nullptr, 0);
        context->PSSetConstantBuffers(0, 1, &constants);
        csInputs[5] = projected_.read.Get();
        context->PSSetShaderResources(0, kInputs, csInputs);
        context->Draw(3, 0);

        context->PSSetShaderResources(0, kInputs, nullSrvs);
        context->OMSetRenderTargets(1, &nullRtv, nullptr);

        historyCamera_[eye] = source;
        valid_[eye] = true;
        return true;
    }

    bool HasCompatibleHistory(int targetEye, Camera const& destination) const noexcept {
        return (targetEye == 0 || targetEye == 1) && valid_[targetEye] &&
               CompatibleHistory(historyCamera_[targetEye], destination);
    }

    void ResetHistory() noexcept { valid_[0] = valid_[1] = false; }

private:
    static constexpr UINT kInputs = 11;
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
        UINT viewOriginX, viewOriginY;
        UINT sourceOriginX, sourceOriginY;
        UINT linearColour;
        UINT padOrigin[3];
    };
    static_assert(sizeof(Parameters) % 16 == 0);

    struct Texture {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> read;
        ComPtr<ID3D11UnorderedAccessView> write;
    };

    struct DepthFormats {
        DXGI_FORMAT tex = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT srv = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT dsv = DXGI_FORMAT_UNKNOWN;
    };

    static DepthFormats MapDepthFormat(DXGI_FORMAT f) noexcept {
        switch (f) {
        case DXGI_FORMAT_R24G8_TYPELESS:
        case DXGI_FORMAT_D24_UNORM_S8_UINT:
        case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
            return {DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, DXGI_FORMAT_D24_UNORM_S8_UINT};
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
        case DXGI_FORMAT_R32_FLOAT:
            return {DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_D32_FLOAT};
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
            return {DXGI_FORMAT_R32G8X24_TYPELESS, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, DXGI_FORMAT_D32_FLOAT_S8X24_UINT};
        default:
            return {};
        }
    }

    struct FullState {
        explicit FullState(ID3D11DeviceContext* c) : ctx(c) {
            ctx->CSGetShader(&cs, csClasses, &csClassCount);
            ctx->CSGetConstantBuffers(0, 1, &csCb);
            ctx->CSGetShaderResources(0, kInputs, csSrvs);
            ctx->CSGetUnorderedAccessViews(0, 2, csUavs);
            ctx->VSGetShader(&vs, vsClasses, &vsClassCount);
            ctx->GSGetShader(&gs, gsClasses, &gsClassCount);
            ctx->HSGetShader(&hs, hsClasses, &hsClassCount);
            ctx->DSGetShader(&ds, dsClasses, &dsClassCount);
            ctx->PSGetShader(&ps, psClasses, &psClassCount);
            ctx->PSGetConstantBuffers(0, 1, &psCb);
            ctx->PSGetShaderResources(0, kInputs, psSrvs);
            ctx->IAGetInputLayout(&il);
            ctx->IAGetPrimitiveTopology(&topo);
            ctx->RSGetState(&rs);
            ctx->RSGetViewports(&vpCount, vps);
            ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, &dsv);
            ctx->OMGetBlendState(&bs, blendFactor, &sampleMask);
            ctx->OMGetDepthStencilState(&dss, &stencilRef);
        }
        ~FullState() {
            ID3D11ShaderResourceView* empty[kInputs]{};
            ID3D11UnorderedAccessView* emptyUav[2]{};
            ctx->CSSetShaderResources(0, kInputs, empty);
            ctx->PSSetShaderResources(0, kInputs, empty);
            ctx->CSSetUnorderedAccessViews(0, 2, emptyUav, nullptr);
            ctx->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, dsv);
            ctx->OMSetBlendState(bs, blendFactor, sampleMask);
            ctx->OMSetDepthStencilState(dss, stencilRef);
            ctx->RSSetState(rs);
            ctx->RSSetViewports(vpCount, vps);
            ctx->IASetInputLayout(il);
            ctx->IASetPrimitiveTopology(topo);
            ctx->VSSetShader(vs, vsClasses, vsClassCount);
            ctx->GSSetShader(gs, gsClasses, gsClassCount);
            ctx->HSSetShader(hs, hsClasses, hsClassCount);
            ctx->DSSetShader(ds, dsClasses, dsClassCount);
            ctx->PSSetShader(ps, psClasses, psClassCount);
            ctx->PSSetConstantBuffers(0, 1, &psCb);
            ctx->PSSetShaderResources(0, kInputs, psSrvs);
            ctx->CSSetUnorderedAccessViews(0, 2, csUavs, nullptr);
            ctx->CSSetShaderResources(0, kInputs, csSrvs);
            ctx->CSSetConstantBuffers(0, 1, &csCb);
            ctx->CSSetShader(cs, csClasses, csClassCount);
            if (cs) cs->Release();
            for (UINT i = 0; i < csClassCount; ++i) if (csClasses[i]) csClasses[i]->Release();
            if (csCb) csCb->Release();
            for (auto* p : csSrvs) if (p) p->Release();
            for (auto* p : csUavs) if (p) p->Release();
            if (vs) vs->Release();
            for (UINT i = 0; i < vsClassCount; ++i) if (vsClasses[i]) vsClasses[i]->Release();
            if (gs) gs->Release();
            for (UINT i = 0; i < gsClassCount; ++i) if (gsClasses[i]) gsClasses[i]->Release();
            if (hs) hs->Release();
            for (UINT i = 0; i < hsClassCount; ++i) if (hsClasses[i]) hsClasses[i]->Release();
            if (ds) ds->Release();
            for (UINT i = 0; i < dsClassCount; ++i) if (dsClasses[i]) dsClasses[i]->Release();
            if (ps) ps->Release();
            for (UINT i = 0; i < psClassCount; ++i) if (psClasses[i]) psClasses[i]->Release();
            if (psCb) psCb->Release();
            for (auto* p : psSrvs) if (p) p->Release();
            if (il) il->Release();
            if (rs) rs->Release();
            for (auto* p : rtvs) if (p) p->Release();
            if (dsv) dsv->Release();
            if (bs) bs->Release();
            if (dss) dss->Release();
        }
        ID3D11DeviceContext* ctx{};
        ID3D11ComputeShader* cs{};
        ID3D11ClassInstance* csClasses[D3D11_SHADER_MAX_INTERFACES]{};
        UINT csClassCount{D3D11_SHADER_MAX_INTERFACES};
        ID3D11Buffer* csCb{};
        ID3D11ShaderResourceView* csSrvs[kInputs]{};
        ID3D11UnorderedAccessView* csUavs[2]{};
        ID3D11VertexShader* vs{};
        ID3D11ClassInstance* vsClasses[D3D11_SHADER_MAX_INTERFACES]{};
        UINT vsClassCount{D3D11_SHADER_MAX_INTERFACES};
        ID3D11GeometryShader* gs{};
        ID3D11ClassInstance* gsClasses[D3D11_SHADER_MAX_INTERFACES]{};
        UINT gsClassCount{D3D11_SHADER_MAX_INTERFACES};
        ID3D11HullShader* hs{};
        ID3D11ClassInstance* hsClasses[D3D11_SHADER_MAX_INTERFACES]{};
        UINT hsClassCount{D3D11_SHADER_MAX_INTERFACES};
        ID3D11DomainShader* ds{};
        ID3D11ClassInstance* dsClasses[D3D11_SHADER_MAX_INTERFACES]{};
        UINT dsClassCount{D3D11_SHADER_MAX_INTERFACES};
        ID3D11PixelShader* ps{};
        ID3D11ClassInstance* psClasses[D3D11_SHADER_MAX_INTERFACES]{};
        UINT psClassCount{D3D11_SHADER_MAX_INTERFACES};
        ID3D11Buffer* psCb{};
        ID3D11ShaderResourceView* psSrvs[kInputs]{};
        ID3D11InputLayout* il{};
        D3D11_PRIMITIVE_TOPOLOGY topo{};
        ID3D11RasterizerState* rs{};
        D3D11_VIEWPORT vps[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
        UINT vpCount{D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE};
        ID3D11RenderTargetView* rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
        ID3D11DepthStencilView* dsv{};
        ID3D11BlendState* bs{};
        float blendFactor[4]{};
        UINT sampleMask{0xffffffffu};
        ID3D11DepthStencilState* dss{};
        UINT stencilRef{};
    };

    static DirectX::XMMATRIX Matrix(vr::motion_capture::View const& view) {
        DirectX::XMFLOAT4X4 rows;
        std::memcpy(&rows, view.tvp.data(), sizeof(rows));
        return DirectX::XMLoadFloat4x4(&rows);
    }

    bool EnsureEngineViews(ID3D11Texture2D* colorTex, DXGI_FORMAT colorFmt, ID3D11Texture2D* depthTex, DXGI_FORMAT depthFmt) {
        if (colorTex != cachedEngineColor_ || !engineColorRtv_) {
            engineColorRtv_.Reset();
            cachedEngineColor_ = nullptr;
            D3D11_RENDER_TARGET_VIEW_DESC rtvDesc{};
            rtvDesc.Format = colorFmt;
            rtvDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
            if (FAILED(device_->CreateRenderTargetView(colorTex, &rtvDesc, &engineColorRtv_))) return false;
            cachedEngineColor_ = colorTex;
        }
        if (depthTex != cachedEngineDepth_ || !engineDepthDsv_) {
            engineDepthDsv_.Reset();
            cachedEngineDepth_ = nullptr;
            auto const df = MapDepthFormat(depthFmt);
            if (df.dsv == DXGI_FORMAT_UNKNOWN) return false;
            D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
            dsvDesc.Format = df.dsv;
            dsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
            dsvDesc.Flags = 0; // writable depth
            if (FAILED(device_->CreateDepthStencilView(depthTex, &dsvDesc, &engineDepthDsv_))) return false;
            cachedEngineDepth_ = depthTex;
        }
        return true;
    }

    bool CreateTex(UINT w, UINT h, DXGI_FORMAT texFmt, DXGI_FORMAT srvFmt, bool read, bool write, Texture& out) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = w;
        d.Height = h;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = texFmt;
        d.BindFlags = (read ? D3D11_BIND_SHADER_RESOURCE : 0) | (write ? D3D11_BIND_UNORDERED_ACCESS : 0);
        out = {};
        if (FAILED(device_->CreateTexture2D(&d, nullptr, &out.texture))) return false;
        if (read) {
            D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
            sd.Format = srvFmt;
            sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            sd.Texture2D.MipLevels = 1;
            if (FAILED(device_->CreateShaderResourceView(out.texture.Get(), &sd, &out.read))) return false;
        }
        if (write && FAILED(device_->CreateUnorderedAccessView(out.texture.Get(), nullptr, &out.write))) return false;
        return true;
    }

    bool CompileShaders() {
#ifdef MEVR_AFW_PRECOMPILED
        return SUCCEEDED(device_->CreateComputeShader(kAfwProject, sizeof(kAfwProject), nullptr, &project_)) &&
               SUCCEEDED(device_->CreateVertexShader(kAfwFullscreenVS, sizeof(kAfwFullscreenVS), nullptr, &fullscreenVs_)) &&
               SUCCEEDED(device_->CreatePixelShader(kAfwResolveHdrAndDepthPS, sizeof(kAfwResolveHdrAndDepthPS), nullptr, &resolvePs_));
#else
        auto compile = [](char const* entry, char const* target, ComPtr<ID3DBlob>& blob) {
            ComPtr<ID3DBlob> errors;
            HRESULT const hr = D3DCompile(kWarpShader, sizeof(kWarpShader) - 1, "AlternateEyeWarp", nullptr, nullptr,
                                          entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors);
            if (FAILED(hr) && errors) OutputDebugStringA(static_cast<char const*>(errors->GetBufferPointer()));
            return SUCCEEDED(hr);
        };
        ComPtr<ID3DBlob> csBlob, vsBlob, psBlob;
        return compile("Project", "cs_5_0", csBlob) &&
               compile("FullscreenVS", "vs_5_0", vsBlob) &&
               compile("ResolveHdrAndDepthPS", "ps_5_0", psBlob) &&
               SUCCEEDED(device_->CreateComputeShader(csBlob->GetBufferPointer(), csBlob->GetBufferSize(), nullptr, &project_)) &&
               SUCCEEDED(device_->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &fullscreenVs_)) &&
               SUCCEEDED(device_->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &resolvePs_));
#endif
    }

    bool Prepare(ID3D11DeviceContext* context, D3D11_TEXTURE2D_DESC const& cDesc, D3D11_TEXTURE2D_DESC const& dDesc,
                 UINT viewW, UINT viewH) {
        auto const df = MapDepthFormat(dDesc.Format);
        if (df.tex == DXGI_FORMAT_UNKNOWN) return false;
        ComPtr<ID3D11Device> device;
        context->GetDevice(&device);
        if (device.Get() != device_.Get()) {
            *this = {};
            device_ = device;
            D3D11_BUFFER_DESC cb{};
            cb.ByteWidth = sizeof(Parameters);
            cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            D3D11_RASTERIZER_DESC rs{};
            rs.FillMode = D3D11_FILL_SOLID;
            rs.CullMode = D3D11_CULL_NONE;
            rs.DepthClipEnable = FALSE;
            D3D11_BLEND_DESC bs{};
            bs.RenderTarget[0].BlendEnable = FALSE;
            bs.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            D3D11_DEPTH_STENCIL_DESC ds{};
            ds.DepthEnable = TRUE;
            ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
            ds.DepthFunc = D3D11_COMPARISON_ALWAYS;
            ds.StencilEnable = FALSE; // preserve UE3's 8-bit stencil plane untouched
            if (FAILED(device->CreateBuffer(&cb, nullptr, &constants_)) ||
                FAILED(device->CreateRasterizerState(&rs, &raster_)) ||
                FAILED(device->CreateBlendState(&bs, &blend_)) ||
                FAILED(device->CreateDepthStencilState(&ds, &depthWriteOnly_)) ||
                !CompileShaders()) return false;
        }
        if (!constants_ || !project_ || !fullscreenVs_ || !resolvePs_) return false;
        if (depthW_ == dDesc.Width && depthH_ == dDesc.Height && viewW_ == viewW && viewH_ == viewH && depthFmt_ == df.tex) return true;
        colorW_ = colorH_ = depthW_ = depthH_ = viewW_ = viewH_ = 0;
        depthFmt_ = DXGI_FORMAT_UNKNOWN;
        engineColorRtv_.Reset();
        engineDepthDsv_.Reset();
        cachedEngineColor_ = cachedEngineDepth_ = nullptr;
        ResetHistory();
        if (!CreateTex(viewW, viewH, cDesc.Format, cDesc.Format, true, false, pass0Color_) ||
            !CreateTex(viewW, viewH, cDesc.Format, cDesc.Format, true, false, nearColor_) ||
            !CreateTex(dDesc.Width, dDesc.Height, df.tex, df.srv, true, false, pass0Depth_) ||
            !CreateTex(dDesc.Width, dDesc.Height, df.tex, df.srv, true, false, nearDepth_) ||
            !CreateTex(viewW, viewH, cDesc.Format, cDesc.Format, true, false, historyColor_[0]) ||
            !CreateTex(viewW, viewH, cDesc.Format, cDesc.Format, true, false, historyColor_[1]) ||
            !CreateTex(viewW, viewH, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, true, true, historyDepth_[0]) ||
            !CreateTex(viewW, viewH, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, true, true, historyDepth_[1]) ||
            !CreateTex(viewW, viewH, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_UINT, true, true, projected_))
            return false;
        colorW_ = cDesc.Width;
        colorH_ = cDesc.Height;
        depthW_ = dDesc.Width;
        depthH_ = dDesc.Height;
        viewW_ = viewW;
        viewH_ = viewH;
        depthFmt_ = df.tex;
        return true;
    }

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11Buffer> constants_;
    ComPtr<ID3D11RasterizerState> raster_;
    ComPtr<ID3D11BlendState> blend_;
    ComPtr<ID3D11DepthStencilState> depthWriteOnly_;
    ComPtr<ID3D11ComputeShader> project_;
    ComPtr<ID3D11VertexShader> fullscreenVs_;
    ComPtr<ID3D11PixelShader> resolvePs_;
    ComPtr<ID3D11RenderTargetView> engineColorRtv_;
    ComPtr<ID3D11DepthStencilView> engineDepthDsv_;
    ID3D11Texture2D* cachedEngineColor_{};
    ID3D11Texture2D* cachedEngineDepth_{};
    Texture pass0Color_, pass0Depth_, nearColor_, nearDepth_;
    Texture historyColor_[2], historyDepth_[2], projected_;
    Camera historyCamera_[2]{};
    bool valid_[2]{};
    UINT colorW_{}, colorH_{}, depthW_{}, depthH_{}, viewW_{}, viewH_{}, pass0ViewX_{}, pass0ViewY_{};
    DXGI_FORMAT depthFmt_{DXGI_FORMAT_UNKNOWN};
};

} // namespace mevr::d3d11::alternate_eye
