// SPDX-License-Identifier: MIT
#include "core/vr/FakeHeadset.hpp"

#include "core/Json.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace mevr::vr::fake_headset {

namespace {

constexpr double kPi = 3.14159265358979323846;

bool InRange(double v, double lo, double hi) { return v >= lo && v <= hi; }

bool Fail(std::string* error, std::string text) {
    if (error) {
        *error = std::move(text);
    }
    return false;
}

} // namespace

std::optional<Profile> ParseProfile(std::string_view json, std::string* error) {
    auto const root = mevr::json::Parse(json, error);
    if (!root) {
        return std::nullopt;
    }
    if (!root->IsObject()) {
        Fail(error, "a profile is a JSON object");
        return std::nullopt;
    }
    Profile p;
    p.name = root->String("name", p.name);
    p.model = root->String("model", p.model);
    p.manufacturer = root->String("manufacturer", p.manufacturer);
    p.trackingSystem = root->String("trackingSystem", p.trackingSystem);
    p.serial = root->String("serial", p.serial);
    double const eyeW = root->Number("eyeWidth", p.eyeWidth);
    double const eyeH = root->Number("eyeHeight", p.eyeHeight);
    double const panelW = root->Number("panelWidth", 0);
    double const panelH = root->Number("panelHeight", 0);
    p.hz = root->Number("hz", p.hz);
    p.ipdMeters = root->Number("ipdMm", p.ipdMeters * 1000.0) / 1000.0;
    p.secondsFromVsyncToPhotons = root->Number("vsyncToPhotonsMs", p.secondsFromVsyncToPhotons * 1000.0) / 1000.0;
    auto const& fov = root->Get("fovDeg");
    p.fov.out = fov.Number("out", p.fov.out);
    p.fov.in = fov.Number("in", p.fov.in);
    p.fov.up = fov.Number("up", p.fov.up);
    p.fov.down = fov.Number("down", p.fov.down);
    p.compositeCopy = root->String("composite", "copy") != "none";
    p.provisional = root->Bool("provisional", false);
    if (!InRange(eyeW, 64, 8192) || !InRange(eyeH, 64, 8192) || !InRange(panelW, 0, 16384) || !InRange(panelH, 0, 16384)) {
        Fail(error, "eye or panel size out of range");
        return std::nullopt;
    }
    if (!InRange(p.hz, 30, 240) || !InRange(p.ipdMeters, 0.04, 0.08) || !InRange(p.secondsFromVsyncToPhotons, 0, 0.05)) {
        Fail(error, "hz, ipdMm or vsyncToPhotonsMs out of range");
        return std::nullopt;
    }
    for (double a : {p.fov.out, p.fov.in, p.fov.up, p.fov.down}) {
        if (!InRange(a, 5, 85)) {
            Fail(error, "a fovDeg half-angle is out of 5-85");
            return std::nullopt;
        }
    }
    p.eyeWidth = static_cast<std::uint32_t>(eyeW);
    p.eyeHeight = static_cast<std::uint32_t>(eyeH);
    p.panelWidth = panelW > 0 ? static_cast<std::uint32_t>(panelW) : 2 * p.eyeWidth;
    p.panelHeight = panelH > 0 ? static_cast<std::uint32_t>(panelH) : p.eyeHeight;
    return p;
}

Tangents ProjectionRaw(EyeFov const& f, bool rightEye) {
    auto const t = [](double deg) { return static_cast<float>(std::tan(deg * kPi / 180.0)); };
    Tangents r;
    r.left = -(rightEye ? t(f.in) : t(f.out));
    r.right = rightEye ? t(f.out) : t(f.in);
    r.top = -t(f.up);
    r.bottom = t(f.down);
    return r;
}

namespace {

template <typename T>
T ReadAt(std::uint8_t const* data, std::size_t offset) {
    T value{};
    std::memcpy(&value, data + offset, sizeof(T));
    return value;
}

void Normalize(double (&q)[4]) {
    double const n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (n > 1e-12) {
        for (double& c : q) {
            c /= n;
        }
    } else {
        q[0] = q[1] = q[2] = 0.0;
        q[3] = 1.0;
    }
}

struct Pose {
    double q[4] = {0, 0, 0, 1};
    double p[3] = {0, 0, 0};
};

Pose Blend(HeadTrack::Key const& a, HeadTrack::Key const& b, double f) {
    Pose out;
    double const dot = a.q[0] * b.q[0] + a.q[1] * b.q[1] + a.q[2] * b.q[2] + a.q[3] * b.q[3];
    double const sign = dot < 0 ? -1.0 : 1.0;
    for (int i = 0; i < 4; ++i) {
        out.q[i] = a.q[i] * (1 - f) + sign * b.q[i] * f;
    }
    Normalize(out.q);
    for (int i = 0; i < 3; ++i) {
        out.p[i] = a.p[i] * (1 - f) + b.p[i] * f;
    }
    return out;
}

// Time into the loop, in [0, periodNs).
std::int64_t Wrap(HeadTrack const& track, std::int64_t timeNs) {
    std::int64_t t = timeNs % track.periodNs;
    return t < 0 ? t + track.periodNs : t;
}

Pose At(HeadTrack const& track, std::int64_t timeNs, bool loop) {
    auto const& keys = track.keys;
    if (keys.empty()) {
        return {};
    }
    std::int64_t const duration = track.DurationNs();
    std::int64_t t = timeNs;
    if (loop && track.periodNs > 0) {
        t = Wrap(track, timeNs);
        if (t > duration) {  // the seam: the last key moving on to the first
            double const span = static_cast<double>(track.periodNs - duration);
            return Blend(keys.back(), keys.front(), span > 0 ? static_cast<double>(t - duration) / span : 0.0);
        }
    }
    t += keys.front().timeNs;
    if (t <= keys.front().timeNs || keys.size() == 1) {
        return Blend(keys.front(), keys.front(), 0.0);
    }
    if (t >= keys.back().timeNs) {
        return Blend(keys.back(), keys.back(), 0.0);
    }
    auto const next = std::upper_bound(keys.begin(), keys.end(), t,
        [](std::int64_t v, HeadTrack::Key const& k) { return v < k.timeNs; });
    HeadTrack::Key const& b = *next;
    HeadTrack::Key const& a = *(next - 1);
    double const span = static_cast<double>(b.timeNs - a.timeNs);
    return Blend(a, b, span > 0 ? static_cast<double>(t - a.timeNs) / span : 0.0);
}

double Distance(double const (&a)[3], double const (&b)[3]) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

double Angle(double const (&a)[4], double const (&b)[4]) {
    double const c = std::abs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
    return 2.0 * std::acos(std::min(c, 1.0));
}

} // namespace

std::optional<HeadTrack> ReadHeadTrack(std::uint8_t const* data, std::size_t size, std::string* error) {
    auto fail = [&](char const* why) -> std::optional<HeadTrack> {
        if (error != nullptr) {
            *error = why;
        }
        return std::nullopt;
    };
    static constexpr char kMagic[8] = {'M', 'E', 'V', 'R', 'R', 'E', 'C', '\0'};
    if (data == nullptr || size < 32 || std::memcmp(data, kMagic, 8) != 0) {
        return fail("not a pose recording (no MEVRREC header)");
    }
    auto const headerBytes = ReadAt<std::uint32_t>(data, 12);
    auto const frameBytes = ReadAt<std::uint32_t>(data, 16);
    if (headerBytes < 32 || frameBytes < 100 || headerBytes > size) {
        return fail("a pose recording with an unknown layout");
    }
    HeadTrack track;
    for (std::size_t at = headerBytes; at + frameBytes <= size; at += frameBytes) {
        std::uint8_t const* const f = data + at;
        if ((ReadAt<std::uint32_t>(f, 8) & 1u) == 0) {
            continue;  // no valid head this frame
        }
        HeadTrack::Key key;
        key.timeNs = ReadAt<std::int64_t>(f, 0);
        float view[2][7];
        for (int e = 0; e < 2; ++e) {
            for (int i = 0; i < 7; ++i) {
                view[e][i] = ReadAt<float>(f, 12 + static_cast<std::size_t>(e) * 44 + static_cast<std::size_t>(i) * 4);
            }
        }
        for (int i = 0; i < 4; ++i) {
            key.q[i] = view[0][i];
        }
        Normalize(key.q);
        for (int i = 0; i < 3; ++i) {
            key.p[i] = 0.5 * (static_cast<double>(view[0][4 + i]) + view[1][4 + i]);
        }
        if (!track.keys.empty() && key.timeNs <= track.keys.back().timeNs) {
            continue;  // times must rise
        }
        track.keys.push_back(key);
    }
    if (track.keys.empty()) {
        return fail("no frame with a valid head");
    }
    // The loop: one mean step after the last key comes the first again. Seamless when that step is no bigger than about
    // twice the largest step within the recording (a full turn recorded without repeating its first pose).
    std::size_t const n = track.keys.size();
    std::int64_t const step = n > 1 ? track.DurationNs() / static_cast<std::int64_t>(n - 1) : 0;
    track.periodNs = track.DurationNs() + step;
    double maxMove = 0, maxTurn = 0;
    for (std::size_t i = 1; i < n; ++i) {
        maxMove = std::max(maxMove, Distance(track.keys[i].p, track.keys[i - 1].p));
        maxTurn = std::max(maxTurn, Angle(track.keys[i].q, track.keys[i - 1].q));
    }
    track.seamless = n > 1 && Distance(track.keys.back().p, track.keys.front().p) <= 2.0 * maxMove + 0.001 &&
        Angle(track.keys.back().q, track.keys.front().q) <= 2.0 * maxTurn + 0.002;
    return track;
}

HeadPose SampleHead(HeadTrack const& track, std::int64_t timeNs, bool loop) {
    HeadPose out;
    Pose const now = At(track, timeNs, loop);
    std::copy(std::begin(now.q), std::end(now.q), out.q);
    std::copy(std::begin(now.p), std::end(now.p), out.p);
    constexpr std::int64_t kHalfNs = 5'000'000;
    Pose const before = At(track, timeNs - kHalfNs, loop);
    Pose const after = At(track, timeNs + kHalfNs, loop);
    double const dt = 2.0 * static_cast<double>(kHalfNs) * 1e-9;
    for (int i = 0; i < 3; ++i) {
        out.velocity[i] = (after.p[i] - before.p[i]) / dt;
    }
    // The world-frame rotation from `before` to `after`: after * conjugate(before).
    double const* const a = after.q;
    double const bx = -before.q[0], by = -before.q[1], bz = -before.q[2], bw = before.q[3];
    double d[4] = {
        a[3] * bx + a[0] * bw + a[1] * bz - a[2] * by,
        a[3] * by - a[0] * bz + a[1] * bw + a[2] * bx,
        a[3] * bz + a[0] * by - a[1] * bx + a[2] * bw,
        a[3] * bw - a[0] * bx - a[1] * by - a[2] * bz,
    };
    if (d[3] < 0) {
        for (double& c : d) {
            c = -c;
        }
    }
    double const s = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (s > 1e-12) {
        double const angle = 2.0 * std::atan2(s, d[3]);
        for (int i = 0; i < 3; ++i) {
            out.angularVelocity[i] = d[i] / s * angle / dt;
        }
    }
    // A loop's seam where the end and the start are apart is a jump, not motion: no velocity across it. A seamless loop
    // (a full turn) keeps its velocity, or SteamVR's prediction would lag at every wrap.
    if (loop && !track.seamless && track.periodNs > 0) {
        std::int64_t const t = Wrap(track, timeNs);
        if (t < kHalfNs || t > track.DurationNs() - kHalfNs) {
            for (int i = 0; i < 3; ++i) {
                out.velocity[i] = 0;
                out.angularVelocity[i] = 0;
            }
        }
    }
    return out;
}

std::int64_t VsyncClock::IndexAfter(double now) const {
    double const k = std::floor((now - origin_) / period_) + 1.0;
    return static_cast<std::int64_t>(k);
}

std::optional<LatePolicy> ParseLatePolicy(std::string_view name) {
    if (name == "hold") {
        return LatePolicy::Hold;
    }
    if (name == "adaptive") {
        return LatePolicy::Adaptive;
    }
    if (name == "free") {
        return LatePolicy::Free;
    }
    return std::nullopt;
}

char const* LatePolicyName(LatePolicy policy) {
    switch (policy) {
    case LatePolicy::Adaptive: return "adaptive";
    case LatePolicy::Free: return "free";
    case LatePolicy::Hold: break;
    }
    return "hold";
}

PanelPacer::Wake PanelPacer::Present(double now, bool repeat) {
    Wake w;
    if (policy_ == LatePolicy::Hold) {
        std::int64_t const index = clock_.IndexAfter(now);
        if (lastIndex_ >= 0 && index > lastIndex_ + 1) {
            w.skipped = index - lastIndex_ - 1;
            w.late = true;
        }
        if (lastIndex_ >= 0 && index <= lastIndex_) {
            w.doubled = true;  // two presents for one vsync: wait for the next one
        }
        std::int64_t const target = std::max(index, lastIndex_ + 1);
        lastIndex_ = target;
        w.at = clock_.TimeOf(target);
        return w;
    }
    double const due = lastScan_ + clock_.Period();
    if (policy_ == LatePolicy::Free && repeat && !repeatPassed_) {
        repeatPassed_ = true;  // the compositor gave up on the app's frame: let it take the frame as soon as it comes
        w.at = now;
        w.scanned = false;
        return w;
    }
    w.late = now > due;
    w.at = w.late ? now : due;
    lastScan_ = w.at;
    repeatPassed_ = false;
    return w;
}

} // namespace mevr::vr::fake_headset
