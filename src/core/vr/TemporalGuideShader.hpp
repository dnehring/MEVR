// SPDX-License-Identifier: MIT
#pragma once

namespace mevr::vr::motion_capture {
// Pixel centres and jitter are measured on the source grid, +Y down. Both TVPs
// include the actual raster jitter. Only the motion exported to SR removes it.
inline constexpr char kTemporalGuideShader[] = R"(
Texture2D<float> worldZ : register(t0);
Texture2D<float> finalZ : register(t1);
Texture2D<float2> history : register(t2);
Texture2D<float4> colour : register(t3);
cbuffer Constants : register(b0) {
    row_major float4x4 toPrevious;
    uint2 size;
    float foregroundClear, infinityZ;
    float2 previousMinusCurrentJitter;
    uint canReuse, compose;
    float currentInfinity, nearInverseDistance;
    float2 reserved;
};
struct Output { float2 history : SV_Target0; float4 guide : SV_Target1; };
Output main(float4 position : SV_Position) {
    int2 xy = int2(position.xy);
    float f = finalZ.Load(int3(xy,0));
    bool foreground = compose != 0 && f != foregroundClear;
    float z = foreground ? f : worldZ.Load(int3(xy,0));
    // LE1 can draw Shepard's arms in world depth. Treat the nearest 60 cm
    // conservatively as well. This also rejects nearby stationary geometry.
    foreground = foreground || abs(z-currentInfinity) >= nearInverseDistance;
    float luma = dot(saturate(colour.Load(int3(xy,0)).rgb), float3(.2126,.7152,.0722));
    Output o;
    // The sign bit tags foreground while retaining every device-depth mantissa bit.
    o.history = float2(asfloat(asuint(z) | (foreground ? 0x80000000u : 0u)), luma);
    o.guide = float4(0,0,-1,foreground ? 2 : 0);
    if (!canReuse) return o;
    float2 ndc = position.xy / size * float2(2,-2) + float2(-1,1);
    float4 q = mul(float4(ndc,z,1),toPrevious);
    if (!all(isfinite(q)) || q.w <= .000001) return o;
    float3 prev = q.xyz / q.w;
    float2 pixel = (prev.xy * float2(.5,-.5) + .5) * size - .5;
    float2 motion = pixel - xy - previousMinusCurrentJitter;
    if (any(abs(motion) > 65504)) return o; // outside the half-float motion format
    o.guide.xy = motion;
    if (any(pixel < 0) || any(pixel > float2(size - 1))) return o;
    int2 base = int2(floor(pixel));
    float2 part = frac(pixel);
    float previousLuma = 0;
    bool touchesForeground = foreground;
    bool consistent = true;
    [unroll] for (int y=0; y<2; ++y) {
        [unroll] for (int x=0; x<2; ++x) {
            float weight = (x ? part.x : 1-part.x) * (y ? part.y : 1-part.y);
            if (weight > 0) {
                float2 old = history.Load(int3(min(base+int2(x,y),int2(size)-1),0));
                consistent = consistent && abs(abs(old.x)-prev.z) <= max(.000002, .02*abs(prev.z-infinityZ));
                touchesForeground = touchesForeground || ((asuint(old.x) & 0x80000000u) != 0);
                previousLuma += old.y * weight;
            }
        }
    }
    if (!consistent) return o;
    o.guide.z = abs(luma-previousLuma);
    // A depth-consistent match still gets rejected by the conservative policy
    // if either endpoint touches foreground. W also carries the fixed-pixel control.
    o.guide.w = (touchesForeground ? 2 : 0) + abs(luma-history.Load(int3(xy,0)).y);
    return o;
}
)";
} // namespace mevr::vr::motion_capture
