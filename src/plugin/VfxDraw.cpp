// SPDX-License-Identifier: MIT
// The power VFX's renderer (plugin/VfxDraw.hpp).
#include "plugin/VfxDraw.hpp"

#include "core/vr/PowerWheel.hpp"
#include "plugin/PowerIcons.hpp"

#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mevr::host::vfx_draw {
namespace {

using Microsoft::WRL::ComPtr;

constexpr char kShader[] = R"(
cbuffer Frame : register(b0) {
    row_major float4x4 view;
    row_major float4x4 proj;
    float4 eyePos;        // xyz: the eye in the room
    float4 params;        // x time (s), y has depth, z has scene colour, w the sprites' soft depth (m)
    float4 viewport;      // xy origin, zw size (pixels)
    float4 tanFov;        // the view's tangents: x left, y right, z up, w down
    float4 shellRight;
    float4 shellUp;
    float4 shellForward;
    float4 shellTip;      // xyz the tip, w opacity
    float4 shellInfo;     // x warp
    float4 palHot;
    float4 palBright;
    float4 palBiotic;
    float4 palDeep;
    float4 palSmoke;
    float4 waveCentre[4]; // xyz, w radius
    float4 waveNormal[4]; // xyz, w width
    float4 waveInfo[4];   // x distort, y glow
    float4 lightPos[4];   // xyz in the eye's view space, w radius
    float4 lightCol[4];   // rgb
    float4 counts;        // x waves, y lights, z bloom, w a full distortion (uv)
    float4 look;          // x chromatic, y room light
    float4 depthInfo;     // the engine's device depth d = x + y / z (z in game units, z of them a metre); y 0: metres already
    float4 depthUv;       // xy the part of the depth texture the viewport covers (its top left)
    float4 move;          // the player's move (research/86 9.11): xy where the dash heads in the viewport (uv), z tunnel, w streak
    float4 palAlt[35];    // the frame's palettes 1..7 (a kit's own colours: the bolt's kinds, the tech hand and the omni-blade, the arm's zones), each hot, bright, biotic, deep, smoke
    float4 emblemPos[9];     // vr::vfx::Emblem: xyz the badge's centre on the armour, w its width (m)
    float4 emblemNormal[9];  // xyz out of the armour, w its alpha
    float4 emblemRight[9];   // xyz its +x on the armour (along the arm), w the armour's bend across it (1/m)
    float4 emblemInfo[9];    // x fill (1 ready), y seconds since ready again, z its zone coordinate, w the seconds still to run
    float4 emblemTint[9];    // rgb its zone's colour (bright), w how far it hovers over the armour (m)
    float4 emblemMeta;       // x how many
};
cbuffer PassParams : register(b1) {
    float4 texel;         // xy the source's texel, zw the destination's size
    float4 passInfo;      // x the filter's radius
};

struct SpriteGpu {
    float3 pos;
    float size;
    float3 vel;
    float stretch;
    float4 colour;
    uint kind;            // 0 mote, 1 needle, 2 arriving needle, 3 wisp, 4 haze, 5 a point of the projection's body
    float life;
    float seed;
    float heat;
    float distort;
    uint palette;         // 0 the draw's (palHot ..), 1..7 palAlt's
    float2 pad;
};
struct TrailGpu {
    float4 pts[8];
    float4 info;          // x width, y heat, z opacity, w palette
    float4 zone[2];       // each point's zone coordinate (vr::vfx Trail `zone`, with the info's bit 17)
};
StructuredBuffer<SpriteGpu> sprites : register(t0);
Texture2D<float4> sceneColour : register(t1);
Texture2D<float> sceneDepth : register(t2);
Texture2D<float4> noiseTex : register(t3);
StructuredBuffer<TrailGpu> trails : register(t4);
Texture2D<float4> source : register(t5);
Texture2D<float4> effectTex : register(t6);
Texture2D<float2> distortTex : register(t7);
SamplerState linearClamp : register(s0);
SamplerState linearWrap : register(s1);

static const float TAU = 6.2831853;

int2 Pixel(float2 svpos) { return int2(svpos - viewport.xy); }

float SceneDepthAt(int2 p) {
    if (params.y < 0.5) return 1e9;
    p = clamp(p, int2(0, 0), int2(viewport.zw) - 1);
    // The depth may be another size than the viewport (the engine's render, an upscaled eye): by place, not by pixel.
    uint w, h;
    sceneDepth.GetDimensions(w, h);
    float2 uv = (float2(p) + 0.5) / viewport.zw * depthUv.xy;
    int2 q = clamp(int2(uv * float2(w, h)), int2(0, 0), int2(w, h) - 1);
    float d = sceneDepth.Load(int3(q, 0));
    if (depthInfo.y != 0.0) {
        float k = d - depthInfo.x;
        if (abs(k) < 1e-9) return 1e9;
        float metres = depthInfo.y / k / depthInfo.z;
        return metres > 0.0 && metres < 1e8 ? metres : 1e9;
    }
    return d > 0.0 ? d : 1e9;
}

// 1 in front of what the eye sees there, fading to 0 within `soft` metres of it, 0 behind it.
float DepthFade(float2 svpos, float depth, float soft) {
    return saturate((SceneDepthAt(Pixel(svpos)) - depth) / soft);
}
// What sits on a surface (the arm's skin: nearOk): seen down to 3 mm behind the depth there, gone 3 mm in front of it.
float SurfaceFade(float2 svpos, float depth) {
    return saturate((SceneDepthAt(Pixel(svpos)) - depth + 0.003) / 0.006);
}
// A decal's test: seen unless something stands more than `tolerance` metres in front of it.
float DepthTest(float2 svpos, float depth, float tolerance) {
    return saturate((SceneDepthAt(Pixel(svpos)) - depth + tolerance) / 0.05);
}

// A palette's colour (`which`: 0 hot, 1 bright, 2 biotic, 3 deep, 4 smoke): palette 0 the draw's, 1..4 the frame's own.
float3 Pal(uint p, uint which) {
    if (p >= 1 && p <= 7) return palAlt[(p - 1) * 5 + which].rgb;
    if (which == 0) return palHot.rgb;
    if (which == 1) return palBright.rgb;
    if (which == 2) return palBiotic.rgb;
    if (which == 3) return palDeep.rgb;
    return palSmoke.rgb;
}

// The palette by heat (1 white-hot .. 0 the dark-energy smoke).
float3 Heat(float h, uint p) {
    h = saturate(h);
    if (h >= 0.75) return lerp(Pal(p, 1), Pal(p, 0), (h - 0.75) / 0.25);
    if (h >= 0.45) return lerp(Pal(p, 2), Pal(p, 1), (h - 0.45) / 0.30);
    if (h >= 0.15) return lerp(Pal(p, 3), Pal(p, 2), (h - 0.15) / 0.30);
    return lerp(Pal(p, 4), Pal(p, 3), h / 0.15);
}
float3 Heat(float h) { return Heat(h, 0); }

// The arm's zones by their coordinate (vr::vfx ZoneAt: 0 cobalt, 1 the draw's violet, 2 magenta, 3 indigo; palettes 5, 0, 6, 7),
// the two either side blended.
float3 HeatZone(float h, float z) {
    z = clamp(z, 0.0, 3.0);
    float i = min(floor(z), 2.0);
    uint a = i < 0.5 ? 5u : (i < 1.5 ? 0u : 6u);
    uint b = i < 0.5 ? 0u : (i < 1.5 ? 6u : 7u);
    return lerp(Heat(h, a), Heat(h, b), z - i);
}

float NearEyeFade(float depth) { return smoothstep(0.25, 0.70, depth); }
float StreamNearFade(float depth) { return smoothstep(0.40, 1.60, depth); }
// The hand's and the arm's own (palette bit 8, vr::vfx `nearOk`): only what nearly touches the eyes fades.
float CloseFade(float depth) { return smoothstep(0.06, 0.16, depth); }

// A light on a surface (vr::vfx Sprite `lights`): its colour times kLitFloor + kLitGain * sqrt(the game's colour there).
static const float kLitFloor = 0.10;
static const float kLitGain = 7.0;

struct Out2 {
    float4 light : SV_Target0;   // premultiplied: rgb light, a what it hides
    float2 offset : SV_Target1;  // the picture's move (uv), added
};

// ---- Sprites: motes, needles along their motion, wisps of noise, shimmer ----------------------------------------------------
struct SpriteOut {
    float4 pos : SV_Position;
    float2 local : TEXCOORD0;
    float4 colour : COLOR0;
    nointerpolation uint kind : KIND;
    nointerpolation float4 extra : TEXCOORD2;  // x life, y seed, z heat, w distort
    float depth : TEXCOORD1;
    nointerpolation uint palette : PALETTE;
};
static const float2 kCorners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };

SpriteOut SpriteVS(uint id : SV_VertexID) {
    SpriteOut o;
    SpriteGpu s = sprites[id / 6];
    float2 c = kCorners[id % 6];
    float3 vp = mul(view, float4(s.pos, 1.0)).xyz;
    float3 vv = mul((float3x3)view, s.vel);
    float2 axis = float2(1.0, 0.0);
    float len = s.size;
    float wide = s.size;
    bool needle = s.kind == 1 || s.kind == 2;
    if (needle) {
        wide = s.size * 3.0;  // room for the halo around the core
        float speed = length(vv);
        if (speed > 1e-4 && vp.z < -1e-3) {
            // The streak lies along its motion as the eye sees it: a needle flying straight away runs toward the view's centre.
            float dt = 0.02;
            float3 vq = vp + vv * dt;
            float2 n0 = vp.xy / -vp.z;
            float2 n1 = vq.xy / -min(vq.z, -1e-3);
            float2 screen = (n1 - n0) * -vp.z;
            float moved = length(screen);
            if (moved > 1e-6) {
                axis = screen / moved;
                len = s.size * (1.0 + (s.stretch - 1.0) * saturate(moved / (speed * dt)));
            }
        }
        len = max(len, wide);
    } else if (s.kind == 3 && length(vv) > 1e-3 && vp.z < -1e-3) {
        // A wisp is a flame drawn out along its motion (the corona rises, the smoke is dragged), its tip leading.
        float3 vq = vp + vv * 0.02;
        float2 screen = (vq.xy / -min(vq.z, -1e-3) - vp.xy / -vp.z) * -vp.z;
        if (length(screen) > 1e-6) axis = normalize(screen);
        len = s.size * s.stretch;
    } else {
        // Shimmer turns slowly about its centre, each its own way.
        float a = s.seed * TAU + params.x * (s.seed - 0.5) * 1.6;
        axis = float2(cos(a), sin(a));
    }
    float2 perp = float2(-axis.y, axis.x);
    vp.xy += axis * c.x * len * 0.5 + perp * c.y * wide * 0.5;
    o.pos = mul(proj, float4(vp, 1.0));
    o.local = c;
    o.colour = s.colour;
    o.kind = s.kind;
    o.extra = float4(s.life, s.seed, s.heat, s.distort);
    o.depth = -vp.z;
    o.palette = s.palette;  // bit 8: nearOk (the pixel shader masks it off)
    return o;
}

Out2 SpritePS(SpriteOut i) {
    Out2 o;
    o.light = 0;
    o.offset = 0;
    uint kind = i.kind;
    // What streams away from the player fades out further from the eyes than what sits on the arms.
    const bool close = (i.palette & 8u) != 0u;  // HLSL: `const` before the type (`bool const` failed every shader, b8014700)
    const bool glowOnly = (i.palette & 16u) != 0u;  // vr::vfx Sprite `glowOnly`: light only, nothing hidden
    const bool lights = (i.palette & 32u) != 0u;    // vr::vfx Sprite `lights`: a light on the surface under it
    // What lies on the arm (nearOk) a few millimetres off the armour is hidden only by what is really in front of it: the soft
    // fade over 6 cm (25 for wisps) left the biotic skin 5% of its light on ME2 (research/106 section 10, round 9).
    float soft = (kind == 3 || kind == 4) ? 0.25 : params.w;
    float fade = close ? SurfaceFade(i.pos.xy, i.depth) : DepthFade(i.pos.xy, i.depth, soft);
    if (fade <= 0.0) discard;
    i.palette = i.palette & 7u;
    float nearFade = close ? CloseFade(i.depth) : (kind == 1 || kind == 2) ? StreamNearFade(i.depth) : NearEyeFade(i.depth);
    float a = i.colour.a * fade * nearFade;
    float2 c = i.local;
    float r2 = dot(c, c);
    if (kind == 0) {
        // A mote: a hot point in a soft glow, flickering.
        float flick = 0.75 + 0.25 * sin(params.x * 60.0 + i.extra.y * 40.0);
        float glow = exp(-r2 * 5.0) * saturate(1.0 - r2);
        float core = exp(-r2 * 45.0);
        o.light = float4((i.colour.rgb * glow * 0.6 + Pal(i.palette, 0) * core * 1.4) * a * flick, 0.0);
        return o;
    }
    if (kind == 5) {
        // A point of the projection's body: a soft dot of its own colour. One that lights the surface under it (`lights`: the arm's
        // energy on the armour) lights the game's own colour there instead, so its plates, edges and seams catch the light (the
        // owner, 2026-12-02); the square root reads the linear colour about as the eye sees it, the floor keeps a little light on
        // near-black armour.
        float glow = exp(-r2 * 3.5) * saturate(1.0 - r2);
        float3 c = i.colour.rgb;
        if (lights && params.z > 0.5) {
            float2 uv = (float2(Pixel(i.pos.xy)) + 0.5) / viewport.zw;
            c *= kLitFloor + kLitGain * sqrt(saturate(sceneColour.SampleLevel(linearClamp, uv, 0).rgb));
            // Where the game gives depth, only on what lies at the light's own depth (the armour, not the floor past its edge).
            if (params.y > 0.5) c *= saturate(1.0 - abs(SceneDepthAt(Pixel(i.pos.xy)) - i.depth) / 0.05);
        }
        o.light = float4(c * glow * a, 0.0);
        return o;
    }
    if (kind == 1 || kind == 2) {
        // A needle: a white-hot core line in its colour's halo, brightest at its head (+x), fading along its tail.
        float t = c.x * 0.5 + 0.5;
        float along = smoothstep(0.0, 0.55, t) * (1.0 - smoothstep(0.88, 1.0, t));
        float core = exp(-c.y * c.y * 40.0);
        float halo = exp(-c.y * c.y * 5.0);
        float head = pow(saturate(t), 12.0) * core;
        float3 light = i.colour.rgb * (core * 0.50 + halo * 0.10) * along + Pal(i.palette, 0) * head * 0.35;
        o.light = float4(light * a, 0.0);
        return o;
    }
    float life = i.extra.x;
    float seed = i.extra.y;
    if (kind == 4) {
        // Shimmer: the picture behind wobbles, nothing drawn.
        float mask = 1.0 - smoothstep(0.25, 1.0, sqrt(r2));
        float2 uv = c * 0.45 + seed * 11.0 + float2(0.0, params.x * 0.9 + life * 0.6);
        float2 n = noiseTex.SampleLevel(linearWrap, uv, 0).rg * 2.0 - 1.0;
        o.offset = n * i.extra.w * mask * fade * counts.w;
        return o;
    }
    // A wisp: a flame of noise flowing back from its tip (+x) through a soft teardrop, eaten away into tendrils as it ages; its
    // densest part hot, its thin parts violet, its edges dark smoke.
    float2 uv = float2(c.x * 0.55 - params.x * 1.1 - life * 0.6, c.y * 0.35) + seed * 7.3;
    float n1 = noiseTex.SampleLevel(linearWrap, uv * 1.7, 0).r;
    float n2 = noiseTex.SampleLevel(linearWrap, uv * 3.9 + float2(params.x * 0.3, seed * 3.1), 0).g;
    float ridge = noiseTex.SampleLevel(linearWrap, uv * 2.2 + seed * 1.7, 0).b;
    float n = n1 * 0.55 + n2 * 0.45;
    // The teardrop: round at the tip, drawn out toward the tail.
    float2 q = float2(c.x * (c.x > 0.0 ? 1.0 : 0.75), c.y * (1.25 - 0.35 * c.x));
    float radial = saturate(1.0 - length(q));
    radial = radial * radial * (3.0 - 2.0 * radial);
    float density = pow(radial, 1.2) * (0.10 + 1.30 * n) + ridge * 0.25 * radial;
    float erode = 0.28 + 0.55 * life;
    // The arm's (glowOnly): smoke with soft edges and a gentler heat, not a flame eaten into hard tendrils (those read as crackling
    // lightning: the judge, round 9).
    float m = glowOnly ? smoothstep(erode - 0.12, erode + 0.32, density) : smoothstep(erode, erode + 0.10, density);
    if (m <= 0.0) discard;
    float excess = saturate((density - erode) * (glowOnly ? 1.3 : 2.2));
    float heat = i.extra.z * (0.30 + 0.70 * excess);
    float3 light = Heat(heat, i.palette) * (0.04 + 0.55 * pow(excess, 1.5)) * m;
    float cover = glowOnly ? 0.0 : m * (1.0 - excess) * 0.45;
    o.light = float4((light + Pal(i.palette, 4) * cover) * a, cover * a);
    o.offset = (float2(n1, n2) * 2.0 - 1.0) * i.extra.w * m * a * counts.w;
    return o;
}

)"
R"(// ---- The biotic arm's badges (vr::vfx::Emblem, research/106 stage 4): one per power, lying on the armour ----------------------
Texture2D<float4> emblemAtlas : register(t6);  // 3 x 3 cells of 256 px: each emblem's icon, white on clear (straight alpha)
struct EmblemOut {
    float4 pos : SV_Position;
    float2 local : TEXCOORD0;  // -1..1 across the badge, y up (the light on the armour reaches past it)
    nointerpolation uint slot : SLOT;
    nointerpolation uint layer : LAYER;
    float depth : TEXCOORD1;
};
// A badge is kEmblemLayers layers (the owner, 2026-12-02: "slightly 3d and hover a few cm above the surface"): 0 its light on the
// armour under it, 1 its arc hovering parallel to the armour (vr::vfx::Emblem `hover`), 2 its icon a little above the arc; each
// kEmblemStrips strips across its width (two triangles each), so it bends round the arm (v2: its +x runs across the arm).
static const uint kEmblemStrips = 4;
static const uint kEmblemLayers = 3;
static const float2 kEmblemStrip[6] = { float2(0, -1), float2(1, -1), float2(1, 1), float2(0, -1), float2(1, 1), float2(0, 1) };

EmblemOut EmblemVS(uint id : SV_VertexID) {
    EmblemOut o;
    uint per = 6 * kEmblemStrips;
    uint e = id / (per * kEmblemLayers);
    uint layer = (id / per) % kEmblemLayers;
    uint local = id % per;
    float2 k = kEmblemStrip[local % 6];
    float2 c = float2(-1.0 + 2.0 * (float(local / 6) + k.x) / float(kEmblemStrips), k.y);
    // Parallel to the armour (the owner, 2026-12-02: "on top of the armor and ... angle aware"): its +x across the arm (v2; reading
    // across it, its up toward the hand), the arm's round falling away under its sides (at the layer's height, the round's radius that
    // much more); half again as wide as it is tall.
    float3 n = normalize(emblemNormal[e].xyz);
    float3 right = normalize(emblemRight[e].xyz - n * dot(emblemRight[e].xyz, n));
    float3 up = cross(n, right);
    float hover = emblemTint[e].w;
    float lift = layer == 0 ? 0.0 : (layer == 1 ? hover : hover + 0.006 * saturate(hover / 0.01));
    float grow = layer == 0 ? 1.5 : 1.0;  // the light on the armour spreads past the badge
    float halfW = emblemPos[e].w * 0.5 * grow, halfH = emblemPos[e].w * 0.5 / 1.5 * grow;
    float x = c.x * halfW;
    float bend = emblemRight[e].w / (1.0 + emblemRight[e].w * lift);
    float3 w = emblemPos[e].xyz + n * lift + right * x + up * (c.y * halfH) - n * (0.5 * bend * x * x);
    float3 vp = mul(view, float4(w, 1.0)).xyz;
    o.pos = mul(proj, float4(vp, 1.0));
    o.local = c * grow;
    o.slot = e;
    o.layer = layer;
    o.depth = -vp.z;
    return o;
}

// A seven-segment digit's coverage at p in its box (x 0..0.6, y 0..1): the emblem's seconds (the badges concept's count).
float SegmentDistance(float2 p, float2 a, float2 b) {
    float2 pa = p - a, ba = b - a;
    float h = saturate(dot(pa, ba) / dot(ba, ba));
    return length(pa - ba * h);
}
float Digit(float2 p, int d) {
    if (any(p < float2(-0.12, -0.12)) || any(p > float2(0.72, 1.12))) return 0.0;
    int m = d == 0 ? 0x3F : d == 1 ? 0x06 : d == 2 ? 0x5B : d == 3 ? 0x4F : d == 4 ? 0x66 : d == 5 ? 0x6D : d == 6 ? 0x7D : d == 7 ? 0x07
          : d == 8 ? 0x7F : 0x6F;  // segments a (top) .. g (middle) as bits 0..6
    float dist = 1e3;
    if (m & 1) dist = min(dist, SegmentDistance(p, float2(0.12, 1.0), float2(0.48, 1.0)));
    if (m & 2) dist = min(dist, SegmentDistance(p, float2(0.58, 0.92), float2(0.58, 0.58)));
    if (m & 4) dist = min(dist, SegmentDistance(p, float2(0.58, 0.42), float2(0.58, 0.08)));
    if (m & 8) dist = min(dist, SegmentDistance(p, float2(0.12, 0.0), float2(0.48, 0.0)));
    if (m & 16) dist = min(dist, SegmentDistance(p, float2(0.02, 0.42), float2(0.02, 0.08)));
    if (m & 32) dist = min(dist, SegmentDistance(p, float2(0.02, 0.92), float2(0.02, 0.58)));
    if (m & 64) dist = min(dist, SegmentDistance(p, float2(0.12, 0.5), float2(0.48, 0.5)));
    return 1.0 - smoothstep(0.06, 0.10, dist);
}
// "4.2" under ten seconds, "12" from ten: centred on x 0 at height `h`, its baseline at y `base` (plate units).
float Count(float2 c, float seconds, float base, float h) {
    float shown = seconds < 9.95 ? floor(seconds * 10.0 + 0.5) / 10.0 : floor(seconds + 0.5);
    float2 p = (c - float2(0.0, base)) / h;
    float coverage = 0.0;
    if (shown < 9.95) {
        int whole = int(floor(shown));
        int tenth = int(floor((shown - whole) * 10.0 + 0.5)) % 10;
        // "d.d": two glyphs 0.6 wide, a dot 0.25 wide between, gaps 0.14.
        float width = 0.6 + 0.14 + 0.12 + 0.14 + 0.6;
        float x0 = -width * 0.5;
        coverage = max(coverage, Digit(p - float2(x0, 0.0), whole));
        coverage = max(coverage, 1.0 - smoothstep(0.07, 0.11, length(p - float2(x0 + 0.74 + 0.06, 0.04))));
        coverage = max(coverage, Digit(p - float2(x0 + 1.0, 0.0), tenth));
    } else {
        int tens = int(shown / 10.0) % 10;
        int ones = int(shown) % 10;
        float x0 = -(0.6 + 0.16 + 0.6) * 0.5;
        coverage = max(coverage, Digit(p - float2(x0, 0.0), tens));
        coverage = max(coverage, Digit(p - float2(x0 + 0.76, 0.0), ones));
    }
    return coverage;
}

// The badge (the badges concept; the owner, 2026-12-01: "just has the icon and the fill"): the power's icon, and beside it to its
// right an arc round it from its top to its bottom, lit from the top as far as the power has recharged, its front bright; the icon
// bright and breathing when ready, dim while it recharges; a flash the moment it is ready again. No container: only light.
Out2 EmblemPS(EmblemOut i) {
    Out2 o;
    o.offset = 0;
    uint e = i.slot;
    float alpha = emblemNormal[e].w;
    float fade = SurfaceFade(i.pos.xy, i.depth) * CloseFade(i.depth) * alpha;
    if (fade <= 0.0) discard;
    float2 q = float2(i.local.x * 1.5, i.local.y);  // half-heights: x -1.5..1.5, y -1..1
    float fill = saturate(emblemInfo[e].x);
    bool ready = fill >= 0.999;
    float3 tint = emblemTint[e].rgb;
    float3 white = float3(1.0, 1.0, 1.0);
    float since = emblemInfo[e].y;
    float flash = since >= 0.0 && since < 0.7 ? 1.0 - since / 0.7 : 0.0;
    float breathe = ready ? 0.88 + 0.12 * sin(params.x * 2.6 + float(e) * 1.3) : 1.0;
    if (i.layer == 0) {
        // Its light on the armour under it: a soft pool in its colour, fuller as it refills, flaring with the flash (what tells the eye
        // the badge floats).
        float2 p = q / float2(1.5, 1.0);
        float d2 = dot(p, p);
        float pool = exp(-d2 * 1.8) * (1.0 - smoothstep(1.6, 2.2, d2));
        if (pool <= 0.002) discard;
        o.light = float4(tint * pool * (0.02 + 0.03 * fill * breathe + 0.08 * flash) * fade, 0.0);
        return o;
    }
    // The icon (layer 2), left of the middle.
    float2 at = q - float2(-0.45, 0.0);
    float2 uv = at * float2(1.0, -1.0) / 1.62 + 0.5;
    float2 cell = float2(e % 3, e / 3);
    float icon = i.layer == 2 && all(uv >= 0.0) && all(uv <= 1.0) ? emblemAtlas.SampleLevel(linearClamp, (cell + uv) / 3.0, 0).a : 0.0;
    // The arc (layer 1) round the icon's right side, top (0) to bottom (0.5 of a turn), lit from the top.
    float r = length(at);
    float turn = atan2(at.x, at.y) / 6.2831853;
    float arcAt = turn >= 0.0 ? turn : -1.0;  // the right side only
    float band = i.layer != 1 ? 0.0
               : (smoothstep(0.86, 0.91, r) * (1.0 - smoothstep(1.01, 1.06, r))) * smoothstep(-0.005, 0.02, arcAt) * smoothstep(0.505, 0.48, arcAt);
    // Behind them (layer 1), a soft dark disc round the icon and its arc that hides the energy running under them, so they stand out
    // of it (the owner, 2026-12-02: "We need the icons to pop better"; the photos' badges sit on a darker patch).
    float backing = i.layer == 1 ? (1.0 - smoothstep(0.75, 1.35, r)) * 0.55 : 0.0;
    if (icon <= 0.002 && band <= 0.002 && backing <= 0.002) discard;
    float reach = fill * 0.5;
    float lit = ready ? 1.0 : smoothstep(reach + 0.004, reach - 0.004, arcAt);
    float front = ready ? 0.0 : exp(-pow((arcAt - reach) / 0.015, 2.0));
    // A third of the light they first had: in the game's HDR picture and its bloom each icon burned into a white blob (2026-12-02); then
    // half again, standing on the dark disc (2026-12-02, "pop better").
    float3 light = lerp(tint, white, 0.50) * icon * (ready ? 0.50 * breathe : 0.22)
                 + tint * band * (0.06 + 0.46 * lit) + lerp(tint, white, 0.6) * band * front * 0.5
                 + lerp(tint, white, 0.5) * (band + icon) * flash * 0.45;
    if (i.layer == 1) {
        o.light = float4(light * fade, backing * fade);
        return o;
    }
    o.light = float4(light * fade, 0.0);
    return o;
}

)"
R"(// ---- Ribbons: a particle's recent path, tapered, a hot core in its halo -----------------------------------------------------
struct TrailOut {
    float4 pos : SV_Position;
    float2 local : TEXCOORD0;  // x 0 head .. 1 tail, y across -1..1
    nointerpolation float4 info : TEXCOORD1;
    float depth : TEXCOORD2;
    float shade : TEXCOORD3;  // the point's share of the opacity (vr::vfx Trail `shade`), between points blended
    float dist : TEXCOORD4;   // metres along the line (vr::vfx Trail `along`)
    float zone : TEXCOORD5;   // the arm's zone coordinate (bit 17)
};
static const float2 kStrip[6] = { float2(0, -1), float2(1, -1), float2(1, 1), float2(0, -1), float2(1, 1), float2(0, 1) };

float3 TrailPoint(TrailGpu t, int k) { return mul(view, float4(t.pts[clamp(k, 0, 7)].xyz, 1.0)).xyz; }

TrailOut TrailVS(uint id : SV_VertexID) {
    TrailOut o;
    TrailGpu t = trails[id / 42];
    uint local = id % 42;
    int seg = int(local / 6);
    float2 c = kStrip[local % 6];
    int k = seg + int(c.x);
    float3 p = TrailPoint(t, k);
    float3 prev = TrailPoint(t, k - 1);
    float3 next = TrailPoint(t, k + 1);
    // The ribbon's direction on the screen at this point, and across it.
    float zp = -min(prev.z, -1e-3), zn = -min(next.z, -1e-3);
    float2 d = prev.xy / zp - next.xy / zn;
    float2 perp = length(d) > 1e-6 ? normalize(float2(-d.y, d.x)) : float2(0.0, 1.0);
    float along = float(k) / 7.0;
    // Bit 16 (vr::vfx Trail `even`): a channel on the arm, as wide and as hot along its whole length (no particle's taper).
    const bool even = (((uint)(t.info.w + 0.5)) & 16u) != 0u;
    // Bit 64 (`billow`): four times, room for the cloud's wandering edge.
    const bool billow = (((uint)(t.info.w + 0.5)) & 64u) != 0u;
    float w = t.info.x * (even ? 1.0 : pow(1.0 - along, 0.8)) * (billow ? 4.0 : 3.0);  // three times the core's width: room for the halo
    p.xy += perp * c.y * w * 0.5;
    o.pos = mul(proj, float4(p, 1.0));
    o.local = float2(along, c.y);
    o.info = t.info;
    o.depth = -p.z;
    float packed = t.pts[clamp(k, 0, 7)].w;  // millimetres along (whole), the shade (the fraction, halved)
    o.dist = floor(packed) * 0.001;
    o.shade = frac(packed) * 2.0;
    int kz = clamp(k, 0, 7);
    o.zone = t.zone[kz >> 2][kz & 3];
    return o;
}

Out2 TrailPS(TrailOut i) {
    Out2 o;
    o.offset = 0;
    uint pw = (uint)(i.info.w + 0.5);
    float fade = (pw & 8u) != 0u ? SurfaceFade(i.pos.xy, i.depth) : DepthFade(i.pos.xy, i.depth, params.w);  // as SpritePS
    if (fade <= 0.0) discard;
    float along = i.local.x;
    float y = i.local.y;
    float core = exp(-y * y * 30.0);
    float halo = exp(-y * y * 4.0);
    const bool even = (pw & 16u) != 0u;  // bit 16: a channel (TrailVS)
    float heat = even ? i.info.y : i.info.y * (1.0 - 0.8 * along);
    float fadeTail = even ? 1.0 : pow(saturate(1.0 - along), 1.6);
    uint p = pw & 7u;  // bit 8: nearOk
    float near = (pw & 8u) != 0u ? CloseFade(i.depth) : StreamNearFade(i.depth);
    // Bit 17 (vr::vfx Trail `zoned`): the arm's zones blended along it, in place of the palette.
    const bool zoned = (pw & 131072u) != 0u;
    float3 tint = zoned ? HeatZone(heat, i.zone) : Heat(heat, p);
    float3 light = tint * (core * 0.55 + halo * 0.12) * fadeTail + (even ? 0.0 : 1.0) * Pal(p, 0) * core * pow(saturate(1.0 - along * 4.0), 3.0) * 0.25;
    // Bit 32 (vr::vfx Trail `soft`): the light a vein gives off, a soft glow across with no line in it.
    if ((pw & 32u) != 0u) {
        float g = exp(-y * y * 3.2);
        if ((pw & 64u) != 0u) {
            // Bit 64 (`billow`): a cloud, not a tube (the owner, 2026-12-01: "far too uniform"): two layers of noise fixed to the line,
            // drifting toward the hand at different speeds so the cloud changes shape as it goes; its edge wanders wider where it is
            // dense and thin where not, and it gathers in pockets with little between.
            float seed = float((pw >> 7u) & 1023u) * 0.1373;
            // (Coarse: the texture's finest octave at 2.1 times was millimetre grain, a speckled fringe: the judge, round 11.)
            float2 uv = float2(i.dist * 3.2 - params.x * 0.08, y * 0.16 + seed);
            float n1 = noiseTex.SampleLevel(linearWrap, uv, 0).a;
            float n2 = noiseTex.SampleLevel(linearWrap, uv * float2(1.5, 1.7) + float2(-params.x * 0.07, seed * 1.9), 0).r;
            float n = n1 * 0.65 + n2 * 0.35;
            float spread = 0.40 + 1.05 * n;
            float yy = y / spread;
            float dense = smoothstep(0.34, 0.80, n);
            g = exp(-yy * yy * 2.2) * (0.03 + 1.9 * dense * dense) * (1.0 - y * y);
        }
        light = tint * g * 0.5;
    }
    o.light = float4(light * i.info.z * i.shade * fade * near, 0.0);
    return o;
}

)"
R"(// ---- The arrowhead: a lens of nested shells, bright contour lines and energy flowing back along it --------------------------
struct ShellIn {
    float3 pos : POSITION;
    float2 uv : TEXCOORD0;
};
struct ShellOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float3 world : TEXCOORD1;
    float depth : TEXCOORD2;
};

ShellOut ShellVS(ShellIn v) {
    ShellOut o;
    float3 w = shellTip.xyz + shellForward.xyz * v.pos.x + shellUp.xyz * v.pos.y + shellRight.xyz * v.pos.z;
    float3 vp = mul(view, float4(w, 1.0)).xyz;
    o.pos = mul(proj, float4(vp, 1.0));
    o.uv = v.uv;
    o.world = w;
    o.depth = -vp.z;
    return o;
}

Out2 ShellPS(ShellOut i) {
    Out2 o;
    float fade = DepthFade(i.pos.xy, i.depth, 0.15) * NearEyeFade(i.depth);
    if (fade <= 0.0) discard;
    float k = floor(i.uv.x);
    float s = frac(i.uv.x);
    float3 n = normalize(cross(ddx(i.world), ddy(i.world)));
    float3 toEye = normalize(eyePos.xyz - i.world);
    float facing = abs(dot(n, toEye));
    float fres = pow(1.0 - facing, 3.0);
    float rim = smoothstep(0.86, 0.985, s) * (1.0 - smoothstep(0.985, 1.0, s));
    float ridge = noiseTex.SampleLevel(linearWrap, float2(i.uv.y * 3.0, s * 0.8 - params.x * 1.8 + k * 0.37), 0).b;
    float flow = pow(saturate(ridge), 3.0) * (0.3 + fres);
    float glow = (0.05 * fres + 0.30 * rim + 0.30 * flow) * (1.0 - 0.22 * k) * smoothstep(0.0, 0.15, s);
    float3 light = Heat(0.55 + 0.35 * rim + 0.25 * flow) * glow;
    float o1 = shellTip.w * fade;
    o.light = float4(light * o1, 0.0);
    // The lens: the picture behind moves along the shell's normal as the eye sees it, most where it leans across the view.
    float3 nv = mul((float3x3)view, n);
    o.offset = nv.xy * float2(1.0, -1.0) * shellInfo.x * fade * (0.35 + 0.65 * (1.0 - facing)) * counts.w * 1.4;
    return o;
}

)"
R"(// ---- Pressure waves: rings in a plane that ripple the picture -------------------------------------------------------------------
struct WaveOut {
    float4 pos : SV_Position;
    float3 world : TEXCOORD0;
    nointerpolation uint index : WAVE;
    float depth : TEXCOORD1;
};

WaveOut WaveVS(uint id : SV_VertexID) {
    WaveOut o;
    uint k = id / 6;
    float2 c = kCorners[id % 6];
    float3 nrm = normalize(waveNormal[k].xyz);
    float3 ref = abs(nrm.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0);
    float3 t1 = normalize(cross(nrm, ref));
    float3 t2 = cross(nrm, t1);
    float extent = waveCentre[k].w + waveNormal[k].w * 1.5;
    float3 w = waveCentre[k].xyz + (t1 * c.x + t2 * c.y) * extent;
    float3 vp = mul(view, float4(w, 1.0)).xyz;
    o.pos = mul(proj, float4(vp, 1.0));
    o.world = w;
    o.index = k;
    o.depth = -vp.z;
    return o;
}

Out2 WavePS(WaveOut i) {
    Out2 o;
    uint k = i.index;
    float fade = DepthTest(i.pos.xy, i.depth, 0.2) * NearEyeFade(i.depth);
    if (fade <= 0.0) discard;
    float3 rel = i.world - waveCentre[k].xyz;
    float d = length(rel);
    float x = (d - waveCentre[k].w) / max(1e-3, waveNormal[k].w * 0.5);
    float band = exp(-x * x * 1.5);
    if (band < 0.01) discard;
    // Outward on its outer half, inward on its inner half: a ripple, not a push.
    float3 radialView = mul((float3x3)view, rel / max(d, 1e-4));
    float2 dir = radialView.xy * float2(1.0, -1.0);
    o.offset = dir * x * band * waveInfo[k].x * fade * counts.w * 2.0;
    float ang = atan2(dot(rel, cross(waveNormal[k].xyz, float3(0.31, 0.62, 0.72))), dot(rel, float3(0.31, 0.62, 0.72)));
    float n = noiseTex.SampleLevel(linearWrap, float2(ang / TAU * 4.0, params.x * 0.6 + k * 0.13), 0).b;
    float edge = exp(-x * x * 5.0);
    o.light = float4(Heat(0.55 + 0.3 * edge) * (band * 0.10 + edge * (0.25 + 0.75 * n)) * waveInfo[k].y * fade, 0.0);
    return o;
}

)"
R"(// ---- Full-screen passes: the bloom and the composite ---------------------------------------------------------------------------
struct FullOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

FullOut FullVS(uint id : SV_VertexID) {
    FullOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv = uv;
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

// Down: the middle and four diagonal taps (a dual filter).
float4 DownPS(FullOut i) : SV_Target {
    float2 t = texel.xy;
    float4 c = source.SampleLevel(linearClamp, i.uv, 0) * 4.0;
    c += source.SampleLevel(linearClamp, i.uv + float2(-t.x, -t.y), 0);
    c += source.SampleLevel(linearClamp, i.uv + float2(t.x, -t.y), 0);
    c += source.SampleLevel(linearClamp, i.uv + float2(-t.x, t.y), 0);
    c += source.SampleLevel(linearClamp, i.uv + float2(t.x, t.y), 0);
    return float4(c.rgb / 8.0, 0.0);
}

// Up: a tent of nine taps, added onto the level above.
float4 UpPS(FullOut i) : SV_Target {
    float2 t = texel.xy * passInfo.x;
    float4 c = source.SampleLevel(linearClamp, i.uv, 0) * 4.0;
    c += (source.SampleLevel(linearClamp, i.uv + float2(-t.x, 0), 0) + source.SampleLevel(linearClamp, i.uv + float2(t.x, 0), 0) +
          source.SampleLevel(linearClamp, i.uv + float2(0, -t.y), 0) + source.SampleLevel(linearClamp, i.uv + float2(0, t.y), 0)) * 2.0;
    c += source.SampleLevel(linearClamp, i.uv + float2(-t.x, -t.y), 0) + source.SampleLevel(linearClamp, i.uv + float2(t.x, -t.y), 0) +
         source.SampleLevel(linearClamp, i.uv + float2(-t.x, t.y), 0) + source.SampleLevel(linearClamp, i.uv + float2(t.x, t.y), 0);
    return float4(c.rgb / 16.0, 0.0);
}

// The eye's view-space place of a pixel at a depth.
float3 ViewPos(int2 p, float depth) {
    float2 f = (float2(p) + 0.5) / viewport.zw;
    return float3(lerp(tanFov.x, tanFov.y, f.x) * depth, lerp(tanFov.z, tanFov.w, f.y) * depth, -depth);
}

// The effect's light on what the eye sees at pixel p (from the scene's depth; nothing on the sky).
float3 RoomLight(int2 p) {
    if (params.y < 0.5 || counts.y < 0.5) return 0;
    float d = SceneDepthAt(p);
    if (d > 1e8) return 0;
    float3 P = ViewPos(p, d);
    float dr = SceneDepthAt(p + int2(1, 0)), dl = SceneDepthAt(p - int2(1, 0));
    float dd = SceneDepthAt(p + int2(0, 1)), du = SceneDepthAt(p - int2(0, 1));
    float3 dx = abs(dr - d) < abs(d - dl) ? ViewPos(p + int2(1, 0), dr) - P : P - ViewPos(p - int2(1, 0), dl);
    float3 dy = abs(dd - d) < abs(d - du) ? ViewPos(p + int2(0, 1), dd) - P : P - ViewPos(p - int2(0, 1), du);
    float3 N = normalize(cross(dy, dx));
    if (dot(N, -P) < 0.0) N = -N;
    float3 sum = 0;
    [unroll] for (int k = 0; k < 4; ++k) {
        if (k >= int(counts.y)) break;
        float3 L = lightPos[k].xyz - P;
        float dist = length(L);
        float q = saturate(1.0 - pow(dist / lightPos[k].w, 2.0));
        float atten = q * q / (1.0 + dist * dist * 0.5);
        float wrap = saturate((dot(N, L / max(dist, 1e-3)) + 0.3) / 1.3);
        sum += lightCol[k].rgb * atten * wrap;
    }
    return sum * look.y;
}

float3 SceneAt(float2 uv) { return sceneColour.SampleLevel(linearClamp, uv, 0).rgb; }

// Light added the way it adds to a picture: never past white, the brightest burning to white.
float3 Emission(float3 e) {
    float3 t = 1.0 - exp(-e);
    float lum = dot(e, float3(0.2126, 0.7152, 0.0722));
    return lerp(t, float3(1.0, 1.0, 1.0), saturate((lum - 2.5) / 6.0));
}

float4 CompositePS(FullOut i) : SV_Target {
    int2 p = int2(i.pos.xy - viewport.xy);
    float2 uv = (float2(p) + 0.5) / viewport.zw;
    float2 off = distortTex.Load(int3(p, 0));
    float2 split = off * look.x;
    float3 scene = float3(SceneAt(uv + off + split).r, SceneAt(uv + off).g, SceneAt(uv + off - split).b);
    // The player's move: the tunnel around the middle of the view (the head's, never the target's: the periphery's motion is what
    // makes a move sickening), the world streaking toward where the dash heads while it sweeps; our effect stays on top, undimmed.
    float2 tanAt = float2(lerp(tanFov.x, tanFov.y, uv.x), lerp(tanFov.z, tanFov.w, uv.y));
    float edge = smoothstep(0.42, 1.0, length(tanAt));
    if (move.w > 0.001) {
        float2 toward = move.xy - uv;
        float3 sum = scene;
        [unroll] for (int k = 1; k <= 7; ++k) sum += SceneAt(uv + off + toward * (move.w * 0.06 * k / 7.0));
        scene = lerp(scene, sum / 8.0, saturate(0.35 + edge));
    }
    if (move.z > 0.001) {
        scene = lerp(scene, scene * 0.15 + palDeep.rgb * 0.06, move.z * edge * 0.92);
    }
    float3 light = RoomLight(p);
    float3 lit = scene + (scene * 1.4 + 0.012) * light;
    float4 effect = effectTex.Load(int3(p, 0));
    float3 em = max(effect.rgb, 0.0) + source.SampleLevel(linearClamp, uv, 0).rgb * counts.z;
    float3 base = saturate(lit * (1.0 - saturate(effect.a)));
    return float4(1.0 - (1.0 - base) * (1.0 - Emission(em)), 1.0);
}

// Without the scene's picture: only the effect and its bloom, over what the target holds.
float4 AddPS(FullOut i) : SV_Target {
    int2 p = int2(i.pos.xy - viewport.xy);
    float2 uv = (float2(p) + 0.5) / viewport.zw;
    float4 effect = effectTex.Load(int3(p, 0));
    float3 em = max(effect.rgb, 0.0) + source.SampleLevel(linearClamp, uv, 0).rgb * counts.z;
    return float4(Emission(em), saturate(effect.a));
}
)";

struct Constants {
    float view[16];
    float proj[16];
    float eyePos[4];
    float params[4];
    float viewport[4];
    float tanFov[4];
    float shellRight[4];
    float shellUp[4];
    float shellForward[4];
    float shellTip[4];
    float shellInfo[4];
    float palHot[4];
    float palBright[4];
    float palBiotic[4];
    float palDeep[4];
    float palSmoke[4];
    float waveCentre[4][4];
    float waveNormal[4][4];
    float waveInfo[4][4];
    float lightPos[4][4];
    float lightCol[4][4];
    float counts[4];
    float look[4];
    float depthInfo[4];
    float depthUv[4];
    float move[4];
    float palAlt[(vr::vfx::kPalettes - 1) * 5][4];  // vr::vfx::kPalettes - 1 palettes of 5 colours (35)
    float emblemPos[9][4];
    float emblemNormal[9][4];
    float emblemRight[9][4];
    float emblemInfo[9][4];
    float emblemTint[9][4];
    float emblemMeta[4];
};
static_assert(vr::vfx::kPalettes == 5, "the shader's palAlt[20] and Pal()'s p <= 4 follow kPalettes");
static_assert(sizeof(Constants) % 16 == 0);
static_assert(vr::vfx::kMaxEmblems == 9, "the shader's emblem arrays hold nine");
// The shader's kEmblemLayers layers (the light on the armour, the arc, the icon) of kEmblemStrips strips of two triangles: a badge
// hovering, bent round the arm.
constexpr int kEmblemVertices = 3 * 4 * 6;
static_assert(sizeof(Constants::palAlt) / sizeof(float[4]) == (vr::vfx::kPalettes - 1) * 5, "the shader's palAlt holds every palette but 0");

struct PassConstants {
    float texel[4];
    float info[4];
};

struct SpriteGpu {
    float pos[3];
    float size;
    float vel[3];
    float stretch;
    float colour[4];
    std::uint32_t kind;
    float life;
    float seed;
    float heat;
    float distort;
    std::uint32_t palette;
    float pad[2];
};
static_assert(sizeof(SpriteGpu) == 80);

struct TrailGpu {
    float pts[8][4];
    float info[4];
    float zone[2][4];
};
static_assert(sizeof(TrailGpu) == 176);

bool Compile(char const* entry, char const* target, ComPtr<ID3DBlob>& out, std::string* error) {
    ComPtr<ID3DBlob> errors;
    HRESULT const hr = D3DCompile(kShader, sizeof(kShader) - 1, "VfxDraw", nullptr, nullptr, entry, target,
        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, out.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(hr)) {
        if (error != nullptr) {
            *error = std::string("vfx draw: ") + entry + ": " +
                     (errors ? std::string(static_cast<char const*>(errors->GetBufferPointer()), errors->GetBufferSize()) : "compile failed");
        }
        return false;
    }
    return true;
}

void Set4(float* dst, float x, float y, float z, float w) {
    dst[0] = x;
    dst[1] = y;
    dst[2] = z;
    dst[3] = w;
}

void SetColour(float* dst, vr::vfx::Colour const& c) { Set4(dst, c.r, c.g, c.b, c.a); }

// The room-to-eye matrix (row-major, for column vectors) of an OpenXR pose, and the eye's D3D projection (depth 0 near, 1 far).
void ViewMatrix(XrPosef const& pose, float* m) {
    XrQuaternionf const q = pose.orientation;
    float const xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float const xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z, wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    // R (the pose's rotation, columns = the eye's axes in the room); the view is R^T (p - t).
    float const r[3][3] = {{1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy)},
                           {2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx)},
                           {2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy)}};
    XrVector3f const t = pose.position;
    for (int row = 0; row < 3; ++row) {
        m[row * 4 + 0] = r[0][row];
        m[row * 4 + 1] = r[1][row];
        m[row * 4 + 2] = r[2][row];
        m[row * 4 + 3] = -(r[0][row] * t.x + r[1][row] * t.y + r[2][row] * t.z);
    }
    Set4(m + 12, 0.0f, 0.0f, 0.0f, 1.0f);
}

void ProjMatrix(XrFovf const& fov, float nearM, float farM, float* m) {
    float const l = std::tan(fov.angleLeft), r = std::tan(fov.angleRight), u = std::tan(fov.angleUp), d = std::tan(fov.angleDown);
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = 2.0f / (r - l);
    m[2] = (r + l) / (r - l);
    m[5] = 2.0f / (u - d);
    m[6] = (u + d) / (u - d);
    m[10] = farM / (nearM - farM);
    m[11] = farM * nearM / (nearM - farM);
    m[14] = -1.0f;
}

XrVector3f Transform(float const* m, XrVector3f p) {
    return {m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7],
            m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]};
}

XrVector3f Cross(XrVector3f a, XrVector3f b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// Tileable noise for the shaders, made once: r and g two value-noise fbms, b ridged filaments, a a coarse fbm.
float Lattice(int x, int y, int period, std::uint32_t seed) {
    x = ((x % period) + period) % period;
    y = ((y % period) + period) % period;
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<float>(h & 0xFFFFFF) / 16777215.0f;
}

float ValueNoise(float x, float y, int period, std::uint32_t seed) {
    int const x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    float const fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
    float const ux = fx * fx * (3.0f - 2.0f * fx), uy = fy * fy * (3.0f - 2.0f * fy);
    float const a = Lattice(x0, y0, period, seed), b = Lattice(x0 + 1, y0, period, seed);
    float const c = Lattice(x0, y0 + 1, period, seed), d = Lattice(x0 + 1, y0 + 1, period, seed);
    return (a + (b - a) * ux) * (1.0f - uy) + (c + (d - c) * ux) * uy;
}

float Fbm(float u, float v, int baseFreq, int octaves, std::uint32_t seed) {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    int freq = baseFreq;
    for (int o = 0; o < octaves; ++o) {
        sum += amp * ValueNoise(u * static_cast<float>(freq), v * static_cast<float>(freq), freq, seed + static_cast<std::uint32_t>(o) * 17u);
        norm += amp;
        amp *= 0.5f;
        freq *= 2;
    }
    return sum / norm;
}

}  // namespace

bool Renderer::MakeNoise() {
    constexpr int kSize = 256;
    std::vector<std::uint8_t> texels(static_cast<std::size_t>(kSize) * kSize * 4);
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            float const u = (static_cast<float>(x) + 0.5f) / kSize, v = (static_cast<float>(y) + 0.5f) / kSize;
            float const r = Fbm(u, v, 4, 5, 1u);
            float const g = Fbm(u, v, 4, 5, 101u);
            float const ridgeBase = Fbm(u, v, 3, 4, 202u);
            float const ridge = std::pow(1.0f - std::fabs(2.0f * ridgeBase - 1.0f), 4.0f);
            float const a = Fbm(u, v, 2, 3, 303u);
            auto to8 = [](float f) { return static_cast<std::uint8_t>(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
            // Spread the fbms over the full range (they bunch around 0.5).
            auto spread = [](float f) { return 0.5f + (f - 0.5f) * 1.8f; };
            std::uint8_t* t = &texels[(static_cast<std::size_t>(y) * kSize + x) * 4];
            t[0] = to8(spread(r));
            t[1] = to8(spread(g));
            t[2] = to8(ridge);
            t[3] = to8(spread(a));
        }
    }
    D3D11_TEXTURE2D_DESC td{};
    td.Width = kSize;
    td.Height = kSize;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{texels.data(), kSize * 4, 0};
    return SUCCEEDED(device_->CreateTexture2D(&td, &data, noise_.ReleaseAndGetAddressOf())) &&
           SUCCEEDED(device_->CreateShaderResourceView(noise_.Get(), nullptr, noiseView_.ReleaseAndGetAddressOf()));
}

bool Renderer::EnsureEmblemAtlas(vr::vfx::Frame const& frame) {
    constexpr unsigned kCell = power_icons::kPixels, kSide = kCell * 3;
    if (!emblemAtlas_) {
        D3D11_TEXTURE2D_DESC td{};
        td.Width = kSide;
        td.Height = kSide;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        std::vector<std::uint32_t> clear(static_cast<std::size_t>(kSide) * kSide, 0u);
        D3D11_SUBRESOURCE_DATA data{clear.data(), kSide * 4, 0};
        if (FAILED(device_->CreateTexture2D(&td, &data, emblemAtlas_.ReleaseAndGetAddressOf())) ||
            FAILED(device_->CreateShaderResourceView(emblemAtlas_.Get(), nullptr, emblemAtlasView_.ReleaseAndGetAddressOf()))) {
            emblemAtlas_.Reset();
            return false;
        }
        emblemIcons_.fill(-1);
    }
    ComPtr<ID3D11DeviceContext> context;
    device_->GetImmediateContext(context.GetAddressOf());
    for (int i = 0; i < frame.emblemCount && i < vr::vfx::kMaxEmblems; ++i) {
        std::int32_t const icon = frame.emblems[static_cast<std::size_t>(i)].icon;
        if (emblemIcons_[static_cast<std::size_t>(i)] == icon) continue;
        // The game's own icon (vr::power_wheel::GameIcon(its frame, ours)) where the cache has it, else ours, painted on the icon
        // painter's worker (power_icons::Ready): the slot stays clear until it is, the badge's plate and arc drawn meanwhile.
        std::shared_ptr<power_icons::Painted const> const painted = power_icons::Ready(icon);
        if (!painted) continue;
        std::vector<std::uint32_t> const& pixels = painted->pixels;
        if (pixels.size() != static_cast<std::size_t>(kCell) * kCell) {
            emblemIcons_[static_cast<std::size_t>(i)] = icon;  // nothing to show: not asked again every frame
            continue;
        }
        D3D11_BOX const box{(static_cast<UINT>(i) % 3) * kCell, (static_cast<UINT>(i) / 3) * kCell, 0,
                            (static_cast<UINT>(i) % 3 + 1) * kCell, (static_cast<UINT>(i) / 3 + 1) * kCell, 1};
        context->UpdateSubresource(emblemAtlas_.Get(), 0, &box, pixels.data(), kCell * 4, 0);
        emblemIcons_[static_cast<std::size_t>(i)] = icon;
    }
    return true;
}

namespace {
struct EntryPoint {
    char const* name;
    char const* target;
};
constexpr EntryPoint kEntries[Shaders::kCount] = {{"SpriteVS", "vs_5_0"}, {"SpritePS", "ps_5_0"}, {"TrailVS", "vs_5_0"}, {"TrailPS", "ps_5_0"},
    {"ShellVS", "vs_5_0"}, {"ShellPS", "ps_5_0"}, {"WaveVS", "vs_5_0"}, {"WavePS", "ps_5_0"},
    {"FullVS", "vs_5_0"}, {"DownPS", "ps_5_0"}, {"UpPS", "ps_5_0"}, {"CompositePS", "ps_5_0"}, {"AddPS", "ps_5_0"},
    {"EmblemVS", "vs_5_0"}, {"EmblemPS", "ps_5_0"}};
}  // namespace

bool CompileShaders(Shaders& out, std::string* error) {
    for (int i = 0; i < Shaders::kCount; ++i) {
        if (!Compile(kEntries[i].name, kEntries[i].target, out.blobs[i], error)) {
            return false;
        }
    }
    return true;
}

bool Renderer::Init(ID3D11Device* device, std::string* error) {
    Shaders shaders;
    return CompileShaders(shaders, error) && Init(device, shaders, error);
}

bool Renderer::Init(ID3D11Device* device, Shaders const& shaders, std::string* error) {
    ready_ = false;
    device_ = device;
    struct Entry {
        char const* name;
        ID3DBlob* blob;
    };
    Entry entries[Shaders::kCount];
    for (int i = 0; i < Shaders::kCount; ++i) {
        entries[i] = {kEntries[i].name, shaders.blobs[i].Get()};
        if (entries[i].blob == nullptr) {
            if (error != nullptr) {
                *error = std::string("vfx draw: ") + kEntries[i].name + " was not compiled";
            }
            return false;
        }
    }
    auto failed = [&](HRESULT hr, char const* what) {
        if (FAILED(hr) && error != nullptr) {
            *error = std::string("vfx draw: ") + what + " failed";
        }
        return FAILED(hr);
    };
    auto vs = [&](int i, ComPtr<ID3D11VertexShader>& out) {
        return !failed(device->CreateVertexShader(entries[i].blob->GetBufferPointer(), entries[i].blob->GetBufferSize(), nullptr,
                           out.ReleaseAndGetAddressOf()), entries[i].name);
    };
    auto ps = [&](int i, ComPtr<ID3D11PixelShader>& out) {
        return !failed(device->CreatePixelShader(entries[i].blob->GetBufferPointer(), entries[i].blob->GetBufferSize(), nullptr,
                           out.ReleaseAndGetAddressOf()), entries[i].name);
    };
    if (!vs(0, spriteVs_) || !ps(1, spritePs_) || !vs(2, trailVs_) || !ps(3, trailPs_) || !vs(4, shellVs_) || !ps(5, shellPs_) ||
        !vs(6, waveVs_) || !ps(7, wavePs_) || !vs(8, fullVs_) || !ps(9, downPs_) || !ps(10, upPs_) || !ps(11, compositePs_) ||
        !ps(12, addPs_) || !vs(13, emblemVs_) || !ps(14, emblemPs_)) {
        return false;
    }
    D3D11_INPUT_ELEMENT_DESC const layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    static_assert(sizeof(vr::vfx::MeshVertex) == 20);
    if (failed(device->CreateInputLayout(layout, 2, entries[4].blob->GetBufferPointer(), entries[4].blob->GetBufferSize(),
                   shellLayout_.ReleaseAndGetAddressOf()), "input layout")) {
        return false;
    }
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(Constants);
    cb.Usage = D3D11_USAGE_DYNAMIC;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (failed(device->CreateBuffer(&cb, nullptr, constants_.ReleaseAndGetAddressOf()), "constants")) {
        return false;
    }
    cb.ByteWidth = sizeof(PassConstants);
    if (failed(device->CreateBuffer(&cb, nullptr, pass_.ReleaseAndGetAddressOf()), "pass constants")) {
        return false;
    }
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    // Effect: premultiplied light (and what it hides) into target 0, the distortion added into target 1.
    D3D11_BLEND_DESC eb{};
    eb.IndependentBlendEnable = TRUE;
    eb.RenderTarget[0].BlendEnable = TRUE;
    eb.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    eb.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    eb.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    eb.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    eb.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    eb.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    eb.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    eb.RenderTarget[1] = eb.RenderTarget[0];
    eb.RenderTarget[1].DestBlend = D3D11_BLEND_ONE;
    eb.RenderTarget[1].DestBlendAlpha = D3D11_BLEND_ONE;
    D3D11_BLEND_DESC op{};
    op.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_BLEND_DESC add = op;
    add.RenderTarget[0].BlendEnable = TRUE;
    add.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    add.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    add.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    add.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    add.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    add.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    // Over what the target holds: colour = src + dst * (1 - a): the AddPS output is already the light to add.
    D3D11_BLEND_DESC pm = add;
    pm.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = FALSE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    D3D11_SAMPLER_DESC sw = sd;
    sw.AddressU = sw.AddressV = sw.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    if (failed(device->CreateRasterizerState(&rd, raster_.ReleaseAndGetAddressOf()), "rasterizer") ||
        failed(device->CreateBlendState(&eb, effectBlend_.ReleaseAndGetAddressOf()), "effect blend") ||
        failed(device->CreateBlendState(&op, opaque_.ReleaseAndGetAddressOf()), "opaque blend") ||
        failed(device->CreateBlendState(&add, additive_.ReleaseAndGetAddressOf()), "additive blend") ||
        failed(device->CreateBlendState(&pm, premultiplied_.ReleaseAndGetAddressOf()), "premultiplied blend") ||
        failed(device->CreateDepthStencilState(&dd, noDepth_.ReleaseAndGetAddressOf()), "depth state") ||
        failed(device->CreateSamplerState(&sd, linearClamp_.ReleaseAndGetAddressOf()), "clamp sampler") ||
        failed(device->CreateSamplerState(&sw, linearWrap_.ReleaseAndGetAddressOf()), "wrap sampler")) {
        return false;
    }
    if (!MakeNoise()) {
        if (error != nullptr) {
            *error = "vfx draw: noise texture failed";
        }
        return false;
    }
    ready_ = true;
    return true;
}

bool Renderer::EnsureSprites(std::size_t count) {
    if (count <= spriteCapacity_ && sprites_) {
        return true;
    }
    std::size_t const capacity = std::max<std::size_t>(1024, count + count / 2);
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = static_cast<UINT>(capacity * sizeof(SpriteGpu));
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = sizeof(SpriteGpu);
    D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = DXGI_FORMAT_UNKNOWN;
    sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    sd.Buffer.NumElements = static_cast<UINT>(capacity);
    if (FAILED(device_->CreateBuffer(&bd, nullptr, sprites_.ReleaseAndGetAddressOf())) ||
        FAILED(device_->CreateShaderResourceView(sprites_.Get(), &sd, spritesView_.ReleaseAndGetAddressOf()))) {
        sprites_.Reset();
        spriteCapacity_ = 0;
        return false;
    }
    spriteCapacity_ = capacity;
    return true;
}

bool Renderer::EnsureTrails(std::size_t count) {
    if (count <= trailCapacity_ && trails_) {
        return true;
    }
    std::size_t const capacity = std::max<std::size_t>(256, count + count / 2);
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = static_cast<UINT>(capacity * sizeof(TrailGpu));
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = sizeof(TrailGpu);
    D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = DXGI_FORMAT_UNKNOWN;
    sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    sd.Buffer.NumElements = static_cast<UINT>(capacity);
    if (FAILED(device_->CreateBuffer(&bd, nullptr, trails_.ReleaseAndGetAddressOf())) ||
        FAILED(device_->CreateShaderResourceView(trails_.Get(), &sd, trailsView_.ReleaseAndGetAddressOf()))) {
        trails_.Reset();
        trailCapacity_ = 0;
        return false;
    }
    trailCapacity_ = capacity;
    return true;
}

bool Renderer::MakeLevel(Level& level, int width, int height, DXGI_FORMAT format) {
    level = {};
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(std::max(1, width));
    td.Height = static_cast<UINT>(std::max(1, height));
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = format;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, level.texture.GetAddressOf())) ||
        FAILED(device_->CreateRenderTargetView(level.texture.Get(), nullptr, level.rtv.GetAddressOf())) ||
        FAILED(device_->CreateShaderResourceView(level.texture.Get(), nullptr, level.srv.GetAddressOf()))) {
        level = {};
        return false;
    }
    level.width = static_cast<int>(td.Width);
    level.height = static_cast<int>(td.Height);
    return true;
}

bool Renderer::EnsureTargets(int width, int height) {
    if (width == targetWidth_ && height == targetHeight_ && effect_.rtv) {
        return true;
    }
    targetWidth_ = targetHeight_ = 0;
    if (!MakeLevel(effect_, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT) || !MakeLevel(distortion_, width, height, DXGI_FORMAT_R16G16_FLOAT)) {
        return false;
    }
    int w = width, h = height;
    for (Level& level : bloom_) {
        w = std::max(1, w / 2);
        h = std::max(1, h / 2);
        if (!MakeLevel(level, w, h, DXGI_FORMAT_R16G16B16A16_FLOAT)) {
            return false;
        }
    }
    targetWidth_ = width;
    targetHeight_ = height;
    return true;
}

void Renderer::SetPass(ID3D11DeviceContext* context, Level const& source, Level const& dest, float radius) {
    PassConstants p{};
    Set4(p.texel, 1.0f / static_cast<float>(source.width), 1.0f / static_cast<float>(source.height), static_cast<float>(dest.width),
         static_cast<float>(dest.height));
    Set4(p.info, radius, 0.0f, 0.0f, 0.0f);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(context->Map(pass_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &p, sizeof(p));
        context->Unmap(pass_.Get(), 0);
    }
    D3D11_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(dest.width), static_cast<float>(dest.height), 0.0f, 1.0f};
    context->RSSetViewports(1, &vp);
}

void Renderer::Draw(ID3D11DeviceContext* context, ID3D11RenderTargetView* target, int x, int y, int width, int height, Eye const& eye,
    Inputs const& inputs, vr::vfx::Frame const& frame, vr::vfx::Settings const& settings, Look const& look) {
    if (!ready_ || context == nullptr || target == nullptr || width <= 0 || height <= 0 || !EnsureTargets(width, height)) {
        return;
    }
    // The arrowhead's mesh, made again when its size changes.
    if (!shellVertices_ || shellRadius_ != settings.shellRadius || shellLength_ != settings.shellLength) {
        vr::vfx::Mesh const mesh = vr::vfx::ShellMesh(vr::vfx::kShells, settings.shellLength, settings.shellRadius, 0.42f, 1.0f);
        D3D11_BUFFER_DESC vb{};
        vb.ByteWidth = static_cast<UINT>(mesh.vertices.size() * sizeof(vr::vfx::MeshVertex));
        vb.Usage = D3D11_USAGE_IMMUTABLE;
        vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vd{mesh.vertices.data(), 0, 0};
        D3D11_BUFFER_DESC ib{};
        ib.ByteWidth = static_cast<UINT>(mesh.indices.size() * sizeof(std::uint32_t));
        ib.Usage = D3D11_USAGE_IMMUTABLE;
        ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA id{mesh.indices.data(), 0, 0};
        shellVertices_.Reset();
        shellIndices_.Reset();
        if (FAILED(device_->CreateBuffer(&vb, &vd, shellVertices_.GetAddressOf())) ||
            FAILED(device_->CreateBuffer(&ib, &id, shellIndices_.GetAddressOf()))) {
            shellVertices_.Reset();
            return;
        }
        shellIndexCount_ = static_cast<UINT>(mesh.indices.size());
        shellRadius_ = settings.shellRadius;
        shellLength_ = settings.shellLength;
    }

    Constants c{};
    ViewMatrix(eye.pose, c.view);
    ProjMatrix(eye.fov, eye.nearM, eye.farM, c.proj);
    Set4(c.eyePos, eye.pose.position.x, eye.pose.position.y, eye.pose.position.z, 1.0f);
    Set4(c.params, inputs.timeS, inputs.sceneDepth != nullptr ? 1.0f : 0.0f, inputs.sceneColour != nullptr ? 1.0f : 0.0f, 0.06f);
    Set4(c.viewport, static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height));
    Set4(c.tanFov, std::tan(eye.fov.angleLeft), std::tan(eye.fov.angleRight), std::tan(eye.fov.angleUp), std::tan(eye.fov.angleDown));
    vr::vfx::Shell const& shell = frame.shell;
    XrVector3f const right = Cross(shell.forward, shell.up);
    Set4(c.shellRight, right.x, right.y, right.z, 0.0f);
    Set4(c.shellUp, shell.up.x, shell.up.y, shell.up.z, 0.0f);
    Set4(c.shellForward, shell.forward.x, shell.forward.y, shell.forward.z, 0.0f);
    Set4(c.shellTip, shell.tip.x, shell.tip.y, shell.tip.z, shell.opacity);
    Set4(c.shellInfo, shell.warp, 0.0f, 0.0f, 0.0f);
    SetColour(c.palHot, settings.hot);
    SetColour(c.palBright, settings.bright);
    SetColour(c.palBiotic, settings.biotic);
    SetColour(c.palDeep, settings.deep);
    SetColour(c.palSmoke, settings.smoke);
    for (int p = 1; p < vr::vfx::kPalettes; ++p) {
        vr::vfx::Palette const pal = (frame.palettesSet & (1u << p)) != 0 ? frame.palettes[static_cast<std::size_t>(p)] : vr::vfx::PaletteOf(settings);
        int const k = (p - 1) * 5;
        SetColour(c.palAlt[k + 0], pal.hot);
        SetColour(c.palAlt[k + 1], pal.bright);
        SetColour(c.palAlt[k + 2], pal.biotic);
        SetColour(c.palAlt[k + 3], pal.deep);
        SetColour(c.palAlt[k + 4], pal.smoke);
    }
    int const waves = std::clamp(frame.waveCount, 0, vr::vfx::kMaxWaves);
    for (int k = 0; k < waves; ++k) {
        vr::vfx::Wave const& w = frame.waves[static_cast<std::size_t>(k)];
        Set4(c.waveCentre[k], w.centre.x, w.centre.y, w.centre.z, w.radius);
        Set4(c.waveNormal[k], w.normal.x, w.normal.y, w.normal.z, w.width);
        Set4(c.waveInfo[k], w.distort, w.glow, 0.0f, 0.0f);
    }
    int const lights = std::clamp(frame.lightCount, 0, vr::vfx::kMaxLights);
    for (int k = 0; k < lights; ++k) {
        vr::vfx::Light const& l = frame.lights[static_cast<std::size_t>(k)];
        XrVector3f const v = Transform(c.view, l.pos);
        Set4(c.lightPos[k], v.x, v.y, v.z, l.radius);
        Set4(c.lightCol[k], l.colour.r, l.colour.g, l.colour.b, 0.0f);
    }
    Set4(c.counts, static_cast<float>(waves), static_cast<float>(lights), look.bloom, look.distortUv);
    int const emblems = std::clamp(frame.emblemCount, 0, vr::vfx::kMaxEmblems);
    for (int k = 0; k < emblems; ++k) {
        vr::vfx::Emblem const& e = frame.emblems[static_cast<std::size_t>(k)];
        Set4(c.emblemPos[k], e.pos.x, e.pos.y, e.pos.z, e.size);
        Set4(c.emblemNormal[k], e.normal.x, e.normal.y, e.normal.z, std::clamp(e.alpha, 0.0f, 1.0f));
        Set4(c.emblemRight[k], e.right.x, e.right.y, e.right.z, e.curve);
        Set4(c.emblemInfo[k], e.fill, e.since, e.zone, e.seconds);
        // Its zone's colour (the arm's zones: 0 cobalt, 1 the draw's violet, 2 magenta, 3 indigo; palettes 5, 0, 6, 7), the two
        // either side blended.
        float const z = std::clamp(e.zone, 0.0f, 3.0f);
        int const lo = std::min(static_cast<int>(z), 2);
        constexpr int kSlots[4] = {5, 0, 6, 7};
        auto bright = [&](int slot) {
            return slot == 0 || (frame.palettesSet & (1u << slot)) == 0 ? settings.bright : frame.palettes[static_cast<std::size_t>(slot)].bright;
        };
        // Or its own palette's (the Tech tile's badges: the omni-tool's orange).
        bool const own = e.palette != 0 && e.palette < vr::vfx::kPalettes && (frame.palettesSet & (1u << e.palette)) != 0;
        vr::vfx::Colour const a = own ? bright(e.palette) : bright(kSlots[lo]), b = own ? a : bright(kSlots[lo + 1]);
        float const f = z - static_cast<float>(lo);
        Set4(c.emblemTint[k], a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, std::clamp(e.hover, 0.0f, 0.1f));
    }
    Set4(c.emblemMeta, static_cast<float>(emblems), 0.0f, 0.0f, 0.0f);
    bool const haveEmblems = emblems > 0 && EnsureEmblemAtlas(frame);
    Set4(c.look, look.chromatic, look.roomLight, 0.0f, 0.0f);
    bool const device = inputs.depthB != 0.0f && inputs.depthUnitsPerMetre > 0.0f;
    Set4(c.depthInfo, device ? inputs.depthA : 0.0f, device ? inputs.depthB : 0.0f, device ? inputs.depthUnitsPerMetre : 1.0f, 0.0f);
    Set4(c.depthUv, inputs.depthUv[0] > 0.0f ? inputs.depthUv[0] : 1.0f, inputs.depthUv[1] > 0.0f ? inputs.depthUv[1] : 1.0f, 0.0f, 0.0f);
    {
        // Where the dash heads, in this eye's viewport (a point 10 m along it); the streaks only while it is in front.
        XrVector3f const ahead = Transform(c.view, {eye.pose.position.x + frame.travel.x * 10.0f,
                                                    eye.pose.position.y + frame.travel.y * 10.0f,
                                                    eye.pose.position.z + frame.travel.z * 10.0f});
        float fx = 0.5f, fy = 0.5f, streak = 0.0f;
        if (ahead.z < -0.1f) {
            float const tx = ahead.x / -ahead.z, ty = ahead.y / -ahead.z;
            fx = (tx - c.tanFov[0]) / (c.tanFov[1] - c.tanFov[0]);
            fy = (ty - c.tanFov[2]) / (c.tanFov[3] - c.tanFov[2]);
            streak = std::clamp(frame.streak, 0.0f, 1.0f);
        }
        Set4(c.move, fx, fy, std::clamp(frame.tunnel, 0.0f, 1.0f), streak);
    }
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return;
    }
    std::memcpy(mapped.pData, &c, sizeof(c));
    context->Unmap(constants_.Get(), 0);

    // The sprites and ribbons that bloom first, then those drawn after the bloom: two ranges of one buffer each. An element's `bloom`
    // is the share of its light in the first; the rest goes into the second, so one between both is packed twice, its opacity split
    // (the effect's blend is premultiplied: the two halves add to the whole light).
    auto share = [](float bloom, int late) {
        float const w = std::clamp(bloom, 0.0f, 1.0f);
        return late == 0 ? w : 1.0f - w;
    };
    constexpr float kNoShare = 0.002f;
    std::size_t spriteCount = 0, trailCount = 0;
    for (vr::vfx::Sprite const& s : frame.sprites) {
        spriteCount += (share(s.bloom, 0) > kNoShare ? 1u : 0u) + (share(s.bloom, 1) > kNoShare ? 1u : 0u);
    }
    for (vr::vfx::Trail const& t : frame.trails) {
        trailCount += (share(t.bloom, 0) > kNoShare ? 1u : 0u) + (share(t.bloom, 1) > kNoShare ? 1u : 0u);
    }
    bool const haveSprites = spriteCount > 0 && EnsureSprites(spriteCount) &&
                             SUCCEEDED(context->Map(sprites_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
    std::size_t spritesBloomed = spriteCount, trailsBloomed = 0;
    if (haveSprites) {
        auto* gpu = static_cast<SpriteGpu*>(mapped.pData);
        std::size_t slot = 0;
        for (int late = 0; late < 2; ++late) {
            for (vr::vfx::Sprite const& s : frame.sprites) {
                float const part = share(s.bloom, late);
                if (part <= kNoShare || slot >= spriteCount) continue;
                SpriteGpu& g = gpu[slot++];
                g = {};
                g.pos[0] = s.pos.x;
                g.pos[1] = s.pos.y;
                g.pos[2] = s.pos.z;
                g.size = s.size;
                g.vel[0] = s.velocity.x;
                g.vel[1] = s.velocity.y;
                g.vel[2] = s.velocity.z;
                g.stretch = s.stretch;
                g.colour[0] = s.colour.r;
                g.colour[1] = s.colour.g;
                g.colour[2] = s.colour.b;
                g.colour[3] = s.colour.a * part;
                g.kind = static_cast<std::uint32_t>(s.kind);
                g.life = s.life;
                g.seed = s.seed;
                g.heat = s.heat;
                g.distort = s.distort;
                g.palette = (s.palette < vr::vfx::kPalettes ? s.palette : 0u) | (s.nearOk != 0 ? 8u : 0u) | (s.glowOnly != 0 ? 16u : 0u) |
                            (s.lights != 0 ? 32u : 0u);
            }
            if (late == 0) spritesBloomed = slot;
        }
        context->Unmap(sprites_.Get(), 0);
    }
    bool const haveTrails = trailCount > 0 && EnsureTrails(trailCount) &&
                            SUCCEEDED(context->Map(trails_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
    trailsBloomed = trailCount;
    if (haveTrails) {
        auto* gpu = static_cast<TrailGpu*>(mapped.pData);
        std::size_t slot = 0;
        for (int late = 0; late < 2; ++late) {
            for (vr::vfx::Trail const& t : frame.trails) {
                float const part = share(t.bloom, late);
                if (part <= kNoShare || slot >= trailCount) continue;
                TrailGpu& g = gpu[slot++];
                g = {};
                for (int k = 0; k < vr::vfx::kTrailPoints; ++k) {
                    XrVector3f const p = t.points[static_cast<std::size_t>(k)];
                    // w: millimetres along the line (whole) and the point's share of the opacity (the fraction, halved).
                    std::size_t const kk = static_cast<std::size_t>(k);
                    float const mm = std::floor(std::clamp(t.along[kk], 0.0f, 60.0f) * 1000.0f);
                    Set4(g.pts[k], p.x, p.y, p.z, mm + std::clamp(t.shade[kk], 0.0f, 1.998f) * 0.5f);
                }
                Set4(g.info, t.width, t.heat, t.opacity * part,
                    static_cast<float>((t.palette < vr::vfx::kPalettes ? t.palette : 0) | (t.nearOk != 0 ? 8 : 0) | (t.even != 0 ? 16 : 0) |
                                       (t.soft != 0 ? 32 : 0) | (t.billow != 0 ? 64 : 0) | ((t.seed & 1023) << 7) | (t.zoned != 0 ? 131072 : 0)));
                for (int k = 0; k < vr::vfx::kTrailPoints; ++k) g.zone[k >> 2][k & 3] = t.zone[static_cast<std::size_t>(k)];
            }
            if (late == 0) trailsBloomed = slot;
        }
        context->Unmap(trails_.Get(), 0);
    }

    float const blendFactor[4] = {0, 0, 0, 0};
    float const zero[4] = {0, 0, 0, 0};
    ID3D11Buffer* cbs[] = {constants_.Get(), pass_.Get()};
    ID3D11SamplerState* samplers[] = {linearClamp_.Get(), linearWrap_.Get()};
    context->VSSetConstantBuffers(0, 2, cbs);
    context->PSSetConstantBuffers(0, 2, cbs);
    context->PSSetSamplers(0, 2, samplers);
    context->VSSetSamplers(0, 2, samplers);
    context->GSSetShader(nullptr, nullptr, 0);
    context->HSSetShader(nullptr, nullptr, 0);
    context->DSSetShader(nullptr, nullptr, 0);
    context->RSSetState(raster_.Get());
    context->OMSetDepthStencilState(noDepth_.Get(), 0);
    ID3D11ShaderResourceView* none[8] = {};
    context->VSSetShaderResources(0, 8, none);
    context->PSSetShaderResources(0, 8, none);

    // 1. The effect and the distortion. The effect's viewport is its own buffer's, at (0, 0): the shaders' pixel arithmetic
    // takes the viewport's origin, so it is set to (0, 0) for these passes.
    context->ClearRenderTargetView(effect_.rtv.Get(), zero);
    context->ClearRenderTargetView(distortion_.rtv.Get(), zero);
    {
        Constants origin = c;
        Set4(origin.viewport, 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
        if (SUCCEEDED(context->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, &origin, sizeof(origin));
            context->Unmap(constants_.Get(), 0);
        }
    }
    D3D11_VIEWPORT ev{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
    context->RSSetViewports(1, &ev);
    ID3D11RenderTargetView* mrt[] = {effect_.rtv.Get(), distortion_.rtv.Get()};
    context->OMSetRenderTargets(2, mrt, nullptr);
    context->OMSetBlendState(effectBlend_.Get(), blendFactor, 0xFFFFFFFF);
    ID3D11ShaderResourceView* drawInputs[] = {haveSprites ? spritesView_.Get() : nullptr, inputs.sceneColour, inputs.sceneDepth, noiseView_.Get(),
                                              haveTrails ? trailsView_.Get() : nullptr};
    context->VSSetShaderResources(0, 5, drawInputs);
    context->PSSetShaderResources(0, 5, drawInputs);

    if (shell.visible && shell.opacity > 0.0f && shellVertices_) {
        UINT const stride = sizeof(vr::vfx::MeshVertex), offset = 0;
        ID3D11Buffer* vbs[] = {shellVertices_.Get()};
        context->IASetVertexBuffers(0, 1, vbs, &stride, &offset);
        context->IASetIndexBuffer(shellIndices_.Get(), DXGI_FORMAT_R32_UINT, 0);
        context->IASetInputLayout(shellLayout_.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(shellVs_.Get(), nullptr, 0);
        context->PSSetShader(shellPs_.Get(), nullptr, 0);
        context->DrawIndexed(shellIndexCount_, 0, 0);
    }
    context->IASetInputLayout(nullptr);
    ID3D11Buffer* noVb[] = {nullptr};
    UINT const zeroStride = 0, zeroOffset = 0;
    context->IASetVertexBuffers(0, 1, noVb, &zeroStride, &zeroOffset);
    context->IASetIndexBuffer(nullptr, DXGI_FORMAT_R32_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if (waves > 0) {
        context->VSSetShader(waveVs_.Get(), nullptr, 0);
        context->PSSetShader(wavePs_.Get(), nullptr, 0);
        context->Draw(static_cast<UINT>(waves * 6), 0);
    }
    if (haveTrails) {
        context->VSSetShader(trailVs_.Get(), nullptr, 0);
        context->PSSetShader(trailPs_.Get(), nullptr, 0);
        context->Draw(static_cast<UINT>(trailsBloomed * 42), 0);
    }
    if (haveSprites) {
        context->VSSetShader(spriteVs_.Get(), nullptr, 0);
        context->PSSetShader(spritePs_.Get(), nullptr, 0);
        context->Draw(static_cast<UINT>(spritesBloomed * 6), 0);
    }
    if (haveEmblems) {
        // Last: the plates sit on the armour over the energy round them.
        ID3D11ShaderResourceView* atlas[] = {emblemAtlasView_.Get()};
        context->PSSetShaderResources(6, 1, atlas);
        context->VSSetShader(emblemVs_.Get(), nullptr, 0);
        context->PSSetShader(emblemPs_.Get(), nullptr, 0);
        context->Draw(static_cast<UINT>(emblems * kEmblemVertices), 0);
    }
    context->VSSetShaderResources(0, 8, none);
    context->PSSetShaderResources(0, 8, none);

    // 2. The bloom: down five levels, then up, each level added onto the one above.
    context->VSSetShader(fullVs_.Get(), nullptr, 0);
    context->OMSetBlendState(opaque_.Get(), blendFactor, 0xFFFFFFFF);
    context->PSSetShader(downPs_.Get(), nullptr, 0);
    Level const* src = &effect_;
    for (Level& level : bloom_) {
        ID3D11RenderTargetView* rtv[] = {level.rtv.Get()};
        context->OMSetRenderTargets(1, rtv, nullptr);
        SetPass(context, *src, level, 1.0f);
        ID3D11ShaderResourceView* srv[] = {src->srv.Get()};
        context->PSSetShaderResources(5, 1, srv);
        context->Draw(3, 0);
        ID3D11ShaderResourceView* unbind[] = {nullptr};
        context->PSSetShaderResources(5, 1, unbind);
        src = &level;
    }
    context->OMSetBlendState(additive_.Get(), blendFactor, 0xFFFFFFFF);
    context->PSSetShader(upPs_.Get(), nullptr, 0);
    for (int k = kBloomLevels - 1; k > 0; --k) {
        ID3D11RenderTargetView* rtv[] = {bloom_[k - 1].rtv.Get()};
        context->OMSetRenderTargets(1, rtv, nullptr);
        SetPass(context, bloom_[k], bloom_[k - 1], 1.0f);
        ID3D11ShaderResourceView* srv[] = {bloom_[k].srv.Get()};
        context->PSSetShaderResources(5, 1, srv);
        context->Draw(3, 0);
        ID3D11ShaderResourceView* unbind[] = {nullptr};
        context->PSSetShaderResources(5, 1, unbind);
    }

    // 2b. The light that adds no glow round itself (the share of each element's beyond its `bloom`: the arm's skin), into the effect
    // after its bloom, as in 1.
    bool const lateTrails = haveTrails && trailsBloomed < trailCount, lateSprites = haveSprites && spritesBloomed < spriteCount;
    if (lateTrails || lateSprites) {
        Constants origin = c;
        Set4(origin.viewport, 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
        if (SUCCEEDED(context->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, &origin, sizeof(origin));
            context->Unmap(constants_.Get(), 0);
        }
        context->RSSetViewports(1, &ev);
        context->OMSetRenderTargets(2, mrt, nullptr);
        context->OMSetBlendState(effectBlend_.Get(), blendFactor, 0xFFFFFFFF);
        context->VSSetShaderResources(0, 5, drawInputs);
        context->PSSetShaderResources(0, 5, drawInputs);
        if (lateTrails) {
            context->VSSetShader(trailVs_.Get(), nullptr, 0);
            context->PSSetShader(trailPs_.Get(), nullptr, 0);
            context->Draw(static_cast<UINT>((trailCount - trailsBloomed) * 42), static_cast<UINT>(trailsBloomed * 42));
        }
        if (lateSprites) {
            context->VSSetShader(spriteVs_.Get(), nullptr, 0);
            context->PSSetShader(spritePs_.Get(), nullptr, 0);
            context->Draw(static_cast<UINT>((spriteCount - spritesBloomed) * 6), static_cast<UINT>(spritesBloomed * 6));
        }
        context->VSSetShaderResources(0, 8, none);
        context->PSSetShaderResources(0, 8, none);
        context->VSSetShader(fullVs_.Get(), nullptr, 0);
    }

    // 3. The composite into the eye's image, at the caller's viewport.
    if (SUCCEEDED(context->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &c, sizeof(c));
        context->Unmap(constants_.Get(), 0);
    }
    D3D11_VIEWPORT vp{static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
    context->RSSetViewports(1, &vp);
    ID3D11RenderTargetView* out[] = {target};
    context->OMSetRenderTargets(1, out, nullptr);
    bool const composite = inputs.sceneColour != nullptr;
    context->OMSetBlendState(composite ? opaque_.Get() : premultiplied_.Get(), blendFactor, 0xFFFFFFFF);
    context->PSSetShader(composite ? compositePs_.Get() : addPs_.Get(), nullptr, 0);
    ID3D11ShaderResourceView* compositeInputs[] = {nullptr, inputs.sceneColour, inputs.sceneDepth, noiseView_.Get(), nullptr,
                                                   bloom_[0].srv.Get(), effect_.srv.Get(), distortion_.srv.Get()};
    context->PSSetShaderResources(0, 8, compositeInputs);
    context->Draw(3, 0);
    context->PSSetShaderResources(0, 8, none);
    ID3D11RenderTargetView* noTargets[2] = {nullptr, nullptr};
    context->OMSetRenderTargets(2, noTargets, nullptr);
}

}  // namespace mevr::host::vfx_draw
