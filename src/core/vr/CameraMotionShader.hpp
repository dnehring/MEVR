// SPDX-License-Identifier: MIT
#pragma once

namespace mevr::vr::motion_capture {

// Unjittered inputs. Current and Previous hold device depth followed by luma. XY = prev - current, in source pixels.
// ZW compare warped and stationary luma error on the SAME visible pixels. Negative ZW excludes a correspondence.
inline constexpr char kCameraMotionShader[] = R"(
cbuffer Camera : register(b0) {
    row_major float4x4 clipToPrevious;
    uint2 size;
    float previousInfinityZ;
    uint padding;
};
StructuredBuffer<float> Current : register(t0);
StructuredBuffer<float> Previous : register(t1);
RWStructuredBuffer<float4> Result : register(u0);

bool sameSurface(float depth, float predicted) {
    // Device depth minus its asymptote is proportional to inverse camera distance for a perspective view.
    return abs(depth - predicted) <= max(0.000002, 0.02 * abs(predicted - previousInfinityZ));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    uint i = id.y * size.x + id.x;
    uint n = size.x * size.y;
    float2 ndc = (id.xy + 0.5) / size * float2(2,-2) + float2(-1,1);
    float4 q = mul(float4(ndc, Current[i], 1), clipToPrevious);
    Result[i] = float4(0,0,-1,-1);
    if (!all(isfinite(q)) || q.w <= 0.000001) return;
    float3 prev = q.xyz / q.w;
    float2 p = (prev.xy * float2(0.5,-0.5) + 0.5) * size - 0.5;
    float2 motion = p - float2(id.xy);
    Result[i] = float4(motion,-1,-1);
    if (any(p < 0) || any(p > float2(size - 1))) return;
    uint2 base = uint2(p);
    float2 fraction = frac(p);
    float value = 0;
    [unroll] for (uint y = 0; y < 2; ++y) {
        [unroll] for (uint x = 0; x < 2; ++x) {
            float weight = (x ? fraction.x : 1 - fraction.x) * (y ? fraction.y : 1 - fraction.y);
            if (weight > 0) {
                uint2 tap = min(base + uint2(x,y), size - 1);
                uint j = tap.y * size.x + tap.x;
                if (!sameSurface(Previous[j], prev.z)) return;
                value += weight * Previous[n + j];
            }
        }
    }
    Result[i] = float4(motion, abs(Current[n+i] - value), abs(Current[n+i] - Previous[n+i]));
}
)";

} // namespace mevr::vr::motion_capture
