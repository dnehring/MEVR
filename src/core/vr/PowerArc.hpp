// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

// The bolt's way round cover (research/86 section 10.10; the owner, 2026-11-24: "focus on automatic", Andromeda's curve): at a
// cast, arcs from the palm to the target are traced against the level, the straight line first, then ever wider bends to the
// left, the right and over, and the gentlest clear one is flown: by our bolt on every game, and on ME2 and ME3 by the game's own
// projectile, steered along it (game/PowerArc). A quadratic Bezier: the start, one control point, the end; its widest
// deviation from the straight line is half the control point's offset. Game-independent: any units, any up; unit-tested in
// tests/PowerArcTests.cpp.
namespace mevr::vr::power_arc {

struct Vec {
    double x = 0.0, y = 0.0, z = 0.0;
};

// Which way an arc bends from the straight line, seen from its start toward its end. Right is cross(up, forward): the right in
// a left-handed world such as Unreal's (X forward, Y right, Z up); in a right-handed one it is the left.
enum class Side : std::uint8_t { Straight = 0, Left, Right, Over, OverLeft, OverRight };
char const* Name(Side side);  // "straight", "left", "right", "over", "over and left", "over and right"

// [PowerWheel] arc* keys.
struct Settings {
    bool on = true;              // arc: 0 flies the straight line, as the games do
    // The bends tried, as the control point's offset from the straight line over the line's length (the arc's widest
    // deviation is half of it): from the gentlest, each tried on every side before the next.
    std::array<float, 5> bends{0.18f, 0.32f, 0.48f, 0.66f, 0.85f};
    int bendCount = 5;
    float maxBendM = 9.0f;       // never a control point further than this off the line (a long shot keeps a sane swing)
    float minLengthM = 1.5f;     // nearer than this: straight (nothing to go round)
    double unitsPerMeter = 1.0;  // the world's (the games': 100)
    bool over = true;            // arcs over the cover too (a lob onto someone crouched behind it)
    bool hooks = true;           // also arcs that bend late (the control point 72% of the way): round cover just in front of the target
    int segments = 8;            // traced pieces per arc
    int maxTraces = 220;         // the search gives up past this many traces (a hitch's bound)
};

struct Arc {
    Vec start, control, end;
    Side side = Side::Straight;
    float bend = 0.0f;           // the control point's offset over the length (0: straight)
    bool late = false;           // a hook: the control point 72% of the way
    bool clear = false;          // every piece traced clear
    bool curved() const { return side != Side::Straight; }
};

// A piece of the way, traced: true when nothing of the level is between `from` and `to`.
using ClearFn = std::function<bool(Vec const& from, Vec const& to)>;

struct Search {
    std::optional<Arc> arc;      // the gentlest clear arc, or none (every one tried meets the level)
    int traces = 0;              // pieces traced
    int tried = 0;               // arcs tried
    bool gaveUp = false;         // stopped at maxTraces
};

// The search: straight first, then for each bend in turn (gentlest first) the sides in order: the side `prefer` leans toward
// first (its component across the line, if any: the hand's push), then the other, then over, over-and-left, over-and-right
// (`over`), each as a middle bend then a late one (`hooks`). Every arc's pieces are traced from its start; the first blocked
// piece ends that arc. `up` is the world's up (unit).
Search Find(Vec start, Vec end, Vec up, Settings const& settings, ClearFn const& clear, Vec prefer = {});

// The arc through its control point, at t in [0, 1], and its direction there (unit; the line's if degenerate).
Vec PointAt(Arc const& arc, double t);
Vec TangentAt(Arc const& arc, double t);
double LengthOf(Arc const& arc);   // along the curve
// The parameter at `distance` along the curve from its start (clamped to [0, 1]).
double ParamAt(Arc const& arc, double distance);
// The control point for an arc from `start` to `end` on `side` with `bend` (as Find makes them).
Vec ControlFor(Vec start, Vec end, Vec up, Side side, float bend, bool late);

// Steering something that flies along an arc at `speed` (units per second): each step its velocity puts it where the curve is
// `speed * dt` further along, from wherever it is now (it converges onto the curve if it started off it), never faster than
// 1.6 times its speed; past the curve's end it flies straight at the end. The end may move (a target that walks): pass the
// arc with its end now.
struct Flight {
    double travelled = 0.0;      // along the curve
    bool done = false;           // past the end
};
Vec Steer(Arc const& arc, Flight& flight, Vec now, double speed, double dt);

}  // namespace mevr::vr::power_arc
