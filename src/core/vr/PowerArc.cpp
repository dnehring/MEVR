// SPDX-License-Identifier: MIT
#include "core/vr/PowerArc.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::vr::power_arc {
namespace {

Vec Add(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec Sub(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec Mul(Vec a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec Cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double Length(Vec a) { return std::sqrt(Dot(a, a)); }
Vec Normalize(Vec a, Vec fallback) {
    double const l = Length(a);
    return l > 1e-9 ? Mul(a, 1.0 / l) : fallback;
}

constexpr int kSamples = 32;          // the curve's length and nearest points, sampled
constexpr double kLateAlong = 0.72;   // a hook's control point, this far along the line
constexpr double kMiddleAlong = 0.5;

// The way from the start toward the end and the two directions across it: right (cross(up, forward)) and over (up, made
// square to the line). `overValid` false when the line is nearly vertical.
struct Frame {
    Vec forward, right, over;
    bool overValid = true;
};
Frame FrameOf(Vec start, Vec end, Vec up) {
    Frame f;
    f.forward = Normalize(Sub(end, start), {1.0, 0.0, 0.0});
    Vec const u = Normalize(up, {0.0, 0.0, 1.0});
    Vec const square = Sub(u, Mul(f.forward, Dot(u, f.forward)));
    f.overValid = Length(square) > 0.2;
    f.over = Normalize(square, {0.0, 0.0, 1.0});
    f.right = Normalize(Cross(u, f.forward), Normalize(Cross(f.over, f.forward), {0.0, 1.0, 0.0}));
    return f;
}

Vec DirectionOf(Frame const& f, Side side) {
    double const d = 0.70710678118654752;
    switch (side) {
    case Side::Left: return Mul(f.right, -1.0);
    case Side::Right: return f.right;
    case Side::Over: return f.over;
    case Side::OverLeft: return Add(Mul(f.over, d), Mul(f.right, -d));
    case Side::OverRight: return Add(Mul(f.over, d), Mul(f.right, d));
    case Side::Straight: break;
    }
    return {};
}

}  // namespace

char const* Name(Side side) {
    switch (side) {
    case Side::Straight: return "straight";
    case Side::Left: return "left";
    case Side::Right: return "right";
    case Side::Over: return "over";
    case Side::OverLeft: return "over and left";
    case Side::OverRight: return "over and right";
    }
    return "?";
}

Vec ControlFor(Vec start, Vec end, Vec up, Side side, float bend, bool late) {
    Vec const line = Sub(end, start);
    if (side == Side::Straight) {
        return Add(start, Mul(line, 0.5));
    }
    Frame const f = FrameOf(start, end, up);
    double const along = late ? kLateAlong : kMiddleAlong;
    return Add(Add(start, Mul(line, along)), Mul(DirectionOf(f, side), static_cast<double>(bend) * Length(line)));
}

Vec PointAt(Arc const& a, double t) {
    t = std::clamp(t, 0.0, 1.0);
    double const s = 1.0 - t;
    return Add(Add(Mul(a.start, s * s), Mul(a.control, 2.0 * s * t)), Mul(a.end, t * t));
}

Vec TangentAt(Arc const& a, double t) {
    t = std::clamp(t, 0.0, 1.0);
    Vec const d = Add(Mul(Sub(a.control, a.start), 2.0 * (1.0 - t)), Mul(Sub(a.end, a.control), 2.0 * t));
    return Normalize(d, Normalize(Sub(a.end, a.start), {1.0, 0.0, 0.0}));
}

double LengthOf(Arc const& a) {
    double total = 0.0;
    Vec previous = a.start;
    for (int i = 1; i <= kSamples; ++i) {
        Vec const p = PointAt(a, static_cast<double>(i) / kSamples);
        total += Length(Sub(p, previous));
        previous = p;
    }
    return total;
}

double ParamAt(Arc const& a, double distance) {
    if (distance <= 0.0) {
        return 0.0;
    }
    double total = 0.0;
    Vec previous = a.start;
    for (int i = 1; i <= kSamples; ++i) {
        double const t = static_cast<double>(i) / kSamples;
        Vec const p = PointAt(a, t);
        double const piece = Length(Sub(p, previous));
        if (total + piece >= distance && piece > 1e-12) {
            return t - (1.0 - (distance - total) / piece) / kSamples;
        }
        total += piece;
        previous = p;
    }
    return 1.0;
}

Search Find(Vec start, Vec end, Vec up, Settings const& settings, ClearFn const& clear, Vec prefer) {
    Search search;
    double const upm = settings.unitsPerMeter > 0.0 ? settings.unitsPerMeter : 1.0;
    double const length = Length(Sub(end, start));
    int const segments = std::clamp(settings.segments, 1, 32);
    auto tryArc = [&](Arc arc) {
        if (search.traces >= settings.maxTraces) {
            search.gaveUp = true;
            return false;
        }
        ++search.tried;
        Vec from = arc.start;
        int const pieces = arc.curved() ? segments : 1;
        for (int i = 1; i <= pieces; ++i) {
            if (search.traces >= settings.maxTraces) {
                search.gaveUp = true;
                return false;
            }
            Vec const to = PointAt(arc, static_cast<double>(i) / pieces);
            ++search.traces;
            if (!clear(from, to)) {
                return false;
            }
            from = to;
        }
        arc.clear = true;
        search.arc = arc;
        return true;
    };
    Arc straight;
    straight.start = start;
    straight.end = end;
    straight.control = Add(start, Mul(Sub(end, start), 0.5));
    if (tryArc(straight) || !settings.on || length < static_cast<double>(settings.minLengthM) * upm) {
        return search;
    }
    Frame const f = FrameOf(start, end, up);
    bool const rightFirst = Dot(prefer, f.right) > 0.0;
    std::vector<Side> sides{rightFirst ? Side::Right : Side::Left, rightFirst ? Side::Left : Side::Right};
    if (settings.over && f.overValid) {
        sides.push_back(Side::Over);
        sides.push_back(rightFirst ? Side::OverRight : Side::OverLeft);
        sides.push_back(rightFirst ? Side::OverLeft : Side::OverRight);
    }
    int const bends = std::clamp(settings.bendCount, 0, static_cast<int>(settings.bends.size()));
    float const capped = length > 1e-9 ? static_cast<float>(static_cast<double>(settings.maxBendM) * upm / length) : 0.0f;
    float lastBend = 0.0f;
    for (int b = 0; b < bends; ++b) {
        float const bend = std::min(settings.bends[static_cast<std::size_t>(b)], capped);
        if (bend <= lastBend + 1e-6f) {
            break;  // capped by maxBendM to what was already tried
        }
        lastBend = bend;
        for (Side const side : sides) {
            for (bool const late : {false, true}) {
                if (late && !settings.hooks) {
                    continue;
                }
                Arc arc;
                arc.start = start;
                arc.end = end;
                arc.side = side;
                arc.bend = bend;
                arc.late = late;
                arc.control = ControlFor(start, end, up, side, bend, late);
                if (tryArc(arc)) {
                    return search;
                }
                if (search.gaveUp) {
                    return search;
                }
            }
        }
    }
    return search;
}

Vec Steer(Arc const& arc, Flight& flight, Vec now, double speed, double dt) {
    dt = std::max(dt, 1e-4);
    speed = std::max(speed, 1.0);
    double const length = LengthOf(arc);
    // Where it is now along the curve: the nearest sampled point; it never goes back along it.
    double best = 1e300, bestAlong = 0.0, along = 0.0;
    Vec previous = arc.start;
    for (int i = 0; i <= kSamples; ++i) {
        Vec const p = PointAt(arc, static_cast<double>(i) / kSamples);
        if (i > 0) {
            along += Length(Sub(p, previous));
        }
        double const d = Length(Sub(p, now));
        if (d < best) {
            best = d;
            bestAlong = along;
        }
        previous = p;
    }
    flight.travelled = std::max(flight.travelled, bestAlong) + speed * dt;
    if (flight.travelled >= length || Length(Sub(arc.end, now)) <= speed * dt) {
        flight.done = true;
        return Mul(Normalize(Sub(arc.end, now), TangentAt(arc, 1.0)), speed);
    }
    Vec const want = PointAt(arc, ParamAt(arc, flight.travelled));
    Vec velocity = Mul(Sub(want, now), 1.0 / dt);
    double const v = Length(velocity);
    if (v > 1.6 * speed) {
        velocity = Mul(velocity, 1.6 * speed / v);
    } else if (v < 0.5 * speed) {
        velocity = Mul(TangentAt(arc, ParamAt(arc, flight.travelled)), speed);
    }
    return velocity;
}

}  // namespace mevr::vr::power_arc
