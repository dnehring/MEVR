// SPDX-License-Identifier: MIT
// Per-eye depth for the projection layer: the range, the gate, the image rules (core/vr/DepthLayer.hpp, research/78).

#include "core/vr/DepthLayer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mevr::vr::depth_layer {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

bool Positive(double v) {
    return v > 0.0;  // +inf counts; NaN doesn't
}

} // namespace

Terms TermsOf(float const projection[16]) {
    Terms t;
    if (projection != nullptr) {
        t.p10 = projection[10];
        t.p11 = projection[11];
        t.p14 = projection[14];
        t.p15 = projection[15];
    }
    return t;
}

Range FromProjection(Terms const& t, double unitsPerMeter) {
    Range r;
    if (!(unitsPerMeter > 0.0) || !std::isfinite(unitsPerMeter)) {
        r.why = "no scale (units per metre)";
        return r;
    }
    if (!std::isfinite(t.p10) || !std::isfinite(t.p11) || !std::isfinite(t.p14) || !std::isfinite(t.p15)) {
        r.why = "a projection term isn't finite";
        return r;
    }
    if (std::fabs(t.p11) < 1e-6) {
        r.why = "not a perspective (P[11] = 0)";
        return r;
    }
    if (std::fabs(t.p15) > 1e-4 * std::fabs(t.p11)) {
        r.why = "not a perspective (P[15] != 0: orthographic or mixed)";
        return r;
    }
    double const a = static_cast<double>(t.p10) / static_cast<double>(t.p11);
    double const b = static_cast<double>(t.p14) / static_cast<double>(t.p11);
    if (std::fabs(b) < 1e-9) {
        r.why = "no near plane (P[14] = 0)";
        return r;
    }
    // d(z) = a + b / z: depth 0 where z = -b / a, depth 1 where z = b / (1 - a), and a at infinity. Forward (b < 0) the
    // depth grows with distance from the near plane at 0 (a > 0) to the far plane at 1 (a > 1), or to infinity at a (a in
    // (0, 1], UE3's epsilon form); reversed (b > 0) it falls from the near plane at 1 (a < 1) to the far plane at 0 (a < 0)
    // or to infinity at a (a in [0, 1)). nearZ is always the distance at minDepth, farZ at maxDepth.
    double const z0 = std::fabs(a) < 1e-9 ? kInf : -b / a;
    double const z1 = std::fabs(1.0 - a) < 1e-9 ? kInf : b / (1.0 - a);
    float minDepth = 0.0f, maxDepth = 1.0f;
    double nearUnits = z0, farUnits = z1;
    if (b < 0.0 && a > 0.0 && a < 1.0 && !std::isinf(z1)) {
        farUnits = kInf;                                   // forward, infinity at depth a
        maxDepth = static_cast<float>(a);
    } else if (b > 0.0 && a > 0.0 && a < 1.0 && !std::isinf(z0)) {
        nearUnits = kInf;                                  // reversed, infinity at depth a
        minDepth = static_cast<float>(a);
    }
    if (!Positive(nearUnits) || !Positive(farUnits) || !(minDepth < maxDepth)) {
        r.why = "a plane behind the eye (depth 0 at " + std::to_string(z0) + " units, 1 at " + std::to_string(z1) + ", a = " +
                std::to_string(a) + ")";
        return r;
    }
    double const z0m = nearUnits, z1m = farUnits;
    if (std::isinf(z0m) && std::isinf(z1m)) {
        r.why = "both planes at infinity";
        return r;
    }
    if (z0m == z1m) {
        r.why = "the planes coincide";
        return r;
    }
    r.valid = true;
    r.a = a;
    r.b = b;
    r.minDepth = r.rawMin = minDepth;
    r.maxDepth = r.rawMax = maxDepth;
    r.nearZ = std::isinf(z0m) ? kInf : z0m / unitsPerMeter;
    r.farZ = std::isinf(z1m) ? kInf : z1m / unitsPerMeter;
    r.reversed = r.nearZ > r.farZ;
    r.infinite = std::isinf(r.nearZ) || std::isinf(r.farZ);
    r.nearPlaneM = std::min(r.nearZ, r.farZ);
    return r;
}

Range Submittable(Range const& exact, double infiniteStandInM) {
    Range r = exact;
    if (!r.valid) {
        return r;
    }
    // The depth is rescaled onto [0, 1] by the pass (rawMin..rawMax -> 0..1): the submitted range spans the whole of it.
    r.minDepth = 0.0f;
    r.maxDepth = 1.0f;
    if (!(infiniteStandInM > 0.0) || !r.infinite) {
        return r;
    }
    double const standIn = std::max(infiniteStandInM, r.nearPlaneM * 10.0);
    if (std::isinf(r.nearZ)) {
        r.nearZ = standIn;
    }
    if (std::isinf(r.farZ)) {
        r.farZ = standIn;
    }
    r.infinite = false;
    return r;
}

double DepthOfDistance(Range const& exact, double unitsPerMeter, double distanceM) {
    double const z = distanceM * unitsPerMeter;
    if (!(z > 0.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return std::isinf(z) ? exact.a : exact.a + exact.b / z;
}

double SubmittedDepth(Range const& s, double engineDepth) {
    double const raw = static_cast<double>(s.rawMax) - static_cast<double>(s.rawMin);
    if (!(raw > 0.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    double const t = std::clamp((engineDepth - static_cast<double>(s.rawMin)) / raw, 0.0, 1.0);
    return static_cast<double>(s.minDepth) + t * (static_cast<double>(s.maxDepth) - static_cast<double>(s.minDepth));
}

double DistanceOfDepth(Range const& s, double depth) {
    double const span = static_cast<double>(s.maxDepth) - static_cast<double>(s.minDepth);
    if (!(span > 0.0)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    double const dn = (depth - static_cast<double>(s.minDepth)) / span;
    double const n = s.nearZ, f = s.farZ;
    if (std::isinf(n)) {   // reversed, infinite: D = farZ / d'
        return dn > 0.0 ? f / dn : kInf;
    }
    if (std::isinf(f)) {   // forward, infinite: D = nearZ / (1 - d')
        return dn < 1.0 ? n / (1.0 - dn) : kInf;
    }
    double const denom = f + dn * (n - f);
    return denom > 0.0 ? n * f / denom : kInf;
}

RoundTrip Check(Range const& exact, Range const& submitted, double unitsPerMeter, double tolerance) {
    RoundTrip out;
    if (!exact.valid || !submitted.valid) {
        return out;
    }
    double const distances[] = {0.15, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 25.0, 50.0, 100.0};
    double const farthest = std::max(exact.nearZ, exact.farZ);
    for (double d : distances) {
        if (d < exact.nearPlaneM * 1.05 || d > farthest * 0.95) {
            continue;
        }
        double const value = DepthOfDistance(exact, unitsPerMeter, d);
        double const back = DistanceOfDepth(submitted, SubmittedDepth(submitted, value));
        double const err = std::isfinite(back) ? std::fabs(back - d) / d : kInf;
        ++out.points;
        if (err > out.worstRelError || out.points == 1) {
            out.worstRelError = err;
            out.worstAtM = d;
        }
    }
    out.ok = out.points > 0 && out.worstRelError <= tolerance;
    return out;
}

char const* Describe(Why why) {
    switch (why) {
    case Why::Submitted: return "submitted";
    case Why::Off: return "off ([Stereo] submitDepth = 0)";
    case Why::NoExtension: return "the runtime has no XR_KHR_composition_layer_depth";
    case Why::NotWorldLayer: return "no world projection layer (a flat panel, the cinema screen, nothing rendered)";
    case Why::HeadLost: return "no located views";
    case Why::NotStereo2: return "not Stereo 2";
    case Why::NotLifeSize: return "not a life-size pair (upstream's convergence shift)";
    case Why::HeldPair: return "a held pair (its depth is gone)";
    case Why::NotGameplay: return "not on foot";
    case Why::MenuOpen: return "a menu is open";
    case Why::HeldView: return "a held view (world UI, galaxy map, a reserved projection)";
    case Why::Fading: return "a dip from black";
    case Why::ViewJumped: return "the eyes jumped (recenter or teleport)";
    case Why::DeclarationRepaired: return "the declared view was repaired";
    case Why::ThreadChanged: return "the Present thread changed (captures dropped)";
    case Why::ThreadMismatch: return "a tap ran on another thread than the Present";
    case Why::NoDepthSource: return "no depth for both eyes in this frame's render";
    case Why::SizeMismatch: return "the depth and colour sizes differ";
    case Why::BadRange: return "no usable depth range from the projection";
    case Why::NoSwapchain: return "no depth swapchain";
    case Why::kCount: break;
    }
    return "?";
}

Why Decide(Facts const& f) {
    if (!f.enabled) return Why::Off;
    if (!f.extension) return Why::NoExtension;
    if (!f.worldLayer) return Why::NotWorldLayer;
    if (!f.headValid) return Why::HeadLost;
    if (!f.stereo2) return Why::NotStereo2;
    if (!f.lifeSize) return Why::NotLifeSize;
    if (!f.pairFresh) return Why::HeldPair;
    if (!f.gameplay) return Why::NotGameplay;
    if (f.menuOpen) return Why::MenuOpen;
    if (f.heldView) return Why::HeldView;
    if (f.fading) return Why::Fading;
    if (f.viewJumped) return Why::ViewJumped;
    if (f.declarationRepaired) return Why::DeclarationRepaired;
    if (f.threadChanged) return Why::ThreadChanged;
    if (f.threadMismatch) return Why::ThreadMismatch;
    if (!f.depthBothEyes) return Why::NoDepthSource;
    if (!f.sizesMatch) return Why::SizeMismatch;
    if (!f.rangeValid) return Why::BadRange;
    if (!f.swapchain) return Why::NoSwapchain;
    return Why::Submitted;
}

bool MayCapture(Facts f) {
    f.headValid = true;
    f.pairFresh = true;
    f.fading = false;
    f.viewJumped = false;
    f.declarationRepaired = false;
    f.threadChanged = false;
    f.threadMismatch = false;
    f.depthBothEyes = true;
    f.sizesMatch = true;
    return Decide(f) == Why::Submitted;
}

bool ThreadFollow::Tap(std::uint32_t id) {
    if (frame == 0) {
        frame = id;
    } else if (id != frame) {
        mixed = true;
    }
    return present != 0 && id == present && !mixed;
}

ThreadFollow::Verdict ThreadFollow::Submit(std::uint32_t id) {
    Verdict v = Verdict::Same;
    if (present == 0) {
        v = Verdict::First;
    } else if (id != present) {
        v = Verdict::Changed;
        ++changes;
    } else if (mixed || (frame != 0 && frame != id)) {
        v = Verdict::Mismatch;
        ++mismatches;
    }
    present = id;
    frame = 0;
    mixed = false;
    return v;
}

SourceChoice ChooseSource(Source setting, int sceneClears, int worldClear, bool worldCopied) {
    if (setting == Source::FinalOnly) {
        return {Source::FinalOnly, SourceWhy::Setting};
    }
    if (worldCopied) {
        return {setting, SourceWhy::WorldCopied};
    }
    if (worldClear <= 0) {
        return {Source::FinalOnly, SourceWhy::NoWorldCopy};
    }
    if (sceneClears < worldClear) {
        return {Source::FinalOnly, SourceWhy::TooFewClears};
    }
    return {Source::FinalOnly, SourceWhy::CopyFailed};
}

char const* Describe(SourceWhy why) {
    switch (why) {
    case SourceWhy::Setting: return "[Stereo] depthSource = final";
    case SourceWhy::WorldCopied: return "the world copied before the foreground";
    case SourceWhy::TooFewClears: return "fewer scene depth clears than depthWorldClear: the render's end alone";
    case SourceWhy::CopyFailed: return "the world copy failed: the render's end alone";
    case SourceWhy::NoWorldCopy: return "no world copy at the foreground's start this frame: the render's end alone";
    case SourceWhy::ForegroundDrewNothing: return "the world (the foreground drew nothing)";
    case SourceWhy::NoForegroundClear: return "the render's end (the foreground pass didn't clear the depth)";
    }
    return "?";
}

bool ReplayWorldCopyDue(int drawsSoFar, int foregroundMark, bool copied) {
    return !copied && foregroundMark >= 0 && drawsSoFar >= foregroundMark;
}

bool TakesWorldCopy(Source setting, int clear, int worldClear) {
    return setting != Source::FinalOnly && clear == worldClear;
}

bool TakesWorldCopyAtForeground(Source setting) {
    return setting != Source::FinalOnly;
}

bool FinalCopyNeeded(Source setting, bool foregroundCleared, std::uint32_t foregroundDraws) {
    if (setting == Source::FinalOnly) {
        return true;
    }
    if (setting == Source::WorldOnly) {
        return false;
    }
    return !foregroundCleared || foregroundDraws > 0;
}

SequelChoice ChooseSequelSource(Source setting, bool worldCopied, bool finalCopied, bool foregroundCleared) {
    if (setting == Source::FinalOnly) {
        return {finalCopied, {Source::FinalOnly, SourceWhy::Setting}};
    }
    if (worldCopied && setting == Source::WorldOnly) {
        return {true, {Source::WorldOnly, SourceWhy::WorldCopied}};
    }
    if (worldCopied && foregroundCleared) {
        return finalCopied ? SequelChoice{true, {Source::Compose, SourceWhy::WorldCopied}}
                           : SequelChoice{true, {Source::WorldOnly, SourceWhy::ForegroundDrewNothing}};
    }
    if (finalCopied) {
        // Nothing cleared the world (the end is whole), or no world copy this frame: the end alone.
        return {true, {Source::FinalOnly, worldCopied || !foregroundCleared ? SourceWhy::NoForegroundClear : SourceWhy::NoWorldCopy}};
    }
    if (worldCopied) {
        return {true, {Source::WorldOnly, SourceWhy::WorldCopied}};   // the foreground didn't clear and no end was copied
    }
    return {false, {Source::FinalOnly, SourceWhy::NoWorldCopy}};
}

bool SourceFits(std::uint32_t depthWidth, std::uint32_t depthHeight, std::uint32_t colourWidth, std::uint32_t colourHeight,
                std::uint32_t samples) {
    return samples == 1 && colourWidth > 0 && colourHeight > 0 && depthWidth >= colourWidth && depthHeight >= colourHeight;
}

int PairLatch::Begin() {
    for (int step = 1; step <= kSlots; ++step) {
        int const slot = ((lastBegun < 0 ? -1 : lastBegun) + step + kSlots) % kSlots;
        if (slot != left && slot != lastCompleted) {
            lastBegun = slot;
            return slot;
        }
    }
    lastBegun = (lastBegun + 1 + kSlots) % kSlots;   // unreachable with three slots and two excluded
    return lastBegun;
}

void PairLatch::Completed(int slot) {
    if (slot < 0 || slot >= kSlots) {
        return;
    }
    lastCompleted = slot;
    if (left >= 0 && slot != left) {
        right = slot;
    }
}

void PairLatch::LeftTaken(std::uint64_t sequence) {
    left = lastCompleted;
    leftSequence = sequence;
    right = -1;
}

PairLatch::Pair PairLatch::PeekPair(std::uint64_t sequence) const {
    Pair p;
    p.left = left;
    p.right = right;
    if (left < 0) {
        p.why = Pair::Why::NoLeft;
    } else if (leftSequence != sequence) {
        p.why = Pair::Why::SequenceMismatch;
    } else if (right < 0 || right == left) {
        p.why = Pair::Why::NoRight;
    } else {
        p.valid = true;
        p.why = Pair::Why::Valid;
    }
    return p;
}

PairLatch::Pair PairLatch::Submit(std::uint64_t sequence) {
    Pair const p = PeekPair(sequence);
    left = -1;
    right = -1;
    lastCompleted = -1;
    leftSequence = 0;
    return p;
}

bool JumpGuard::Step(float const centre[3], float const quat[4]) {
    bool jumped = false;
    if (have) {
        float const dx = centre[0] - position[0], dy = centre[1] - position[1], dz = centre[2] - position[2];
        float const dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        float const dot = std::fabs(quat[0] * orientation[0] + quat[1] * orientation[1] + quat[2] * orientation[2] +
                                    quat[3] * orientation[3]);
        float const angleDeg = 2.0f * std::acos(std::min(1.0f, dot)) * 57.2957795f;
        jumped = !(dist <= maxM) || !(angleDeg <= maxDeg);   // NaN counts as a jump
    }
    have = true;
    for (int i = 0; i < 3; ++i) position[i] = centre[i];
    for (int i = 0; i < 4; ++i) orientation[i] = quat[i];
    if (jumped) {
        held = holdFrames;
    }
    if (held > 0) {
        --held;
        return true;
    }
    return false;
}

int SourceTexel(int dst, int dstSize, int srcSize) {
    if (dstSize <= 0 || srcSize <= 0) {
        return 0;
    }
    long long const s = ((2LL * dst + 1) * srcSize) / (2LL * dstSize);
    return static_cast<int>(std::clamp<long long>(s, 0, srcSize - 1));
}

float Compose(float world, float final, float foregroundClear) {
    return final != foregroundClear ? final : world;
}

float Rescale(float depth, float depthMin, float depthScale) {
    float const v = (depth - depthMin) * depthScale;
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

char const* ResampleShader() {
    return R"(
Texture2D<float> gWorld : register(t0);
Texture2D<float> gFinal : register(t1);
cbuffer Constants : register(b0) {
    uint2 gSrc;
    uint2 gDst;
    float gForegroundClear;
    uint gSource;
    float gDepthMin;
    float gDepthScale;
};
float4 VSMain(uint id : SV_VertexID) : SV_Position {
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float PSMain(float4 pos : SV_Position) : SV_Depth {
    uint2 d = uint2(pos.xy);
    // SV_Position includes the viewport origin in the packed right eye.
    if (d.x >= gDst.x) d.x -= gDst.x;
    uint2 s = min(((2 * d + 1) * gSrc) / (2 * gDst), gSrc - 1);
    float f = gFinal.Load(int3(s, 0));
    float w = gWorld.Load(int3(s, 0));
    float v = gSource == 1 ? f : gSource == 2 ? w : (f != gForegroundClear ? f : w);
    return saturate((v - gDepthMin) * gDepthScale);
}
)";
}

std::uint8_t Shade(double distanceM) {
    if (!(distanceM > 0.0) || !std::isfinite(distanceM)) {
        return 0;
    }
    double const t = std::clamp(std::log10(distanceM / 0.1) / 4.0, 0.0, 1.0);
    return static_cast<std::uint8_t>(std::lround(255.0 - t * (255.0 - 16.0)));
}

Alignment EdgeAlignment(std::vector<float> const& distanceM, std::vector<float> const& luma, int width, int height,
                        int maxShift) {
    Alignment out;
    std::size_t const n = static_cast<std::size_t>(width > 0 ? width : 0) * static_cast<std::size_t>(height > 0 ? height : 0);
    if (width < 8 || height < 8 || distanceM.size() != n || luma.size() != n || maxShift < 0) {
        return out;
    }
    auto at = [width](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x); };
    std::vector<float> logD(n);
    for (std::size_t i = 0; i < n; ++i) {
        float const d = distanceM[i];
        logD[i] = std::log(d > 0.0f && std::isfinite(d) ? std::min(d, 1.0e5f) : 1.0e5f);
    }
    std::vector<float> grad(n, 0.0f);
    double sum = 0.0;
    std::size_t counted = 0;
    for (int y = 0; y + 1 < height; ++y) {
        for (int x = 0; x + 1 < width; ++x) {
            float const g = std::fabs(luma[at(x + 1, y)] - luma[at(x, y)]) + std::fabs(luma[at(x, y + 1)] - luma[at(x, y)]);
            grad[at(x, y)] = g;
            sum += g;
            ++counted;
        }
    }
    double const meanGrad = counted > 0 ? sum / static_cast<double>(counted) : 0.0;
    if (!(meanGrad > 1e-6)) {
        return out;
    }
    float const edge = std::log(1.15f);
    int const border = maxShift + 1;
    std::vector<std::size_t> edges;
    for (int y = border; y + border < height; ++y) {
        for (int x = border; x + border < width; ++x) {
            float const here = logD[at(x, y)];
            if (std::fabs(logD[at(x + 1, y)] - here) > edge || std::fabs(logD[at(x, y + 1)] - here) > edge) {
                edges.push_back(at(x, y));
            }
        }
    }
    out.depthEdges = static_cast<int>(edges.size());
    if (edges.size() < 50) {
        return out;
    }
    std::size_t const stride = std::max<std::size_t>(1, edges.size() / 200000);
    auto score = [&](int dx, int dy) {
        double s = 0.0;
        std::size_t k = 0;
        long long const offset = static_cast<long long>(dy) * width + dx;
        for (std::size_t i = 0; i < edges.size(); i += stride) {
            s += grad[static_cast<std::size_t>(static_cast<long long>(edges[i]) + offset)];
            ++k;
        }
        return k > 0 ? s / static_cast<double>(k) / meanGrad : 0.0;
    };
    out.scoreAtZero = score(0, 0);
    out.bestScore = out.scoreAtZero;
    for (int dy = -maxShift; dy <= maxShift; ++dy) {
        for (int dx = -maxShift; dx <= maxShift; ++dx) {
            if (dx == 0 && dy == 0) continue;
            double const s = score(dx, dy);
            if (s > out.bestScore) {
                out.bestScore = s;
                out.dx = dx;
                out.dy = dy;
            }
        }
    }
    out.valid = true;
    return out;
}

} // namespace mevr::vr::depth_layer
