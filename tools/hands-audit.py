# SPDX-License-Identifier: MIT
"""Reads `mevr armik trace` CSVs (game/HandsTrace, research/84) and says where the drawn hands go wrong, per trace, standing and
moving apart (the mesh's speed over 30 units a second is moving):

    python tools/hands-audit.py <hands-trace-*.csv> ... [--rows]

Per tick (one game frame) and hand, in the view's tracking space (centimetres):
  seen     the drawn wrist against the goal arm IK published for that frame (in the frame it was computed in): what the
           pipeline adds to the controllers' own latency. Zero in a perfect pipeline, whatever the hands and the body do.
  frame    the goal carried by the mesh's move since (what the writer was asked to draw) against the goal: the view moving
           otherwise than the mesh between the goals and the draw.
  writer   the drawn wrist against the carried goal: what the writer left of it (reach, a step correction, contact).
  latency  the controllers now against the goal: one tick of the hand's own motion (the lag every frame has, smooth).
  jitter   the seen error's change from one tick to the next: a stutter is a jitter near the seen error's size, a steady
           offset has none.
Moving ticks around a hitch (a tick past 1.6 times the usual one, and the tick after it) are a group of their own. Also the
ticks' length, the renders per tick (the host view's samples) and the share of ticks where the goals were solved
in their own frame (core/ik/GoalStep: the camera bone moved past its threshold)."""
import csv
import math
import sys


def pct(values, p):
    if not values:
        return float("nan")
    v = sorted(values)
    k = (len(v) - 1) * p / 100.0
    lo = math.floor(k)
    hi = min(lo + 1, len(v) - 1)
    return v[lo] + (v[hi] - v[lo]) * (k - lo)


def vec(row, prefix):
    try:
        return tuple(float(row[prefix + a]) for a in "XYZ")
    except (KeyError, ValueError, TypeError):
        return None


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def norm(a):
    return math.sqrt(sum(x * x for x in a))


def stats(values):
    if not values:
        return "    -"
    return f"p50 {pct(values, 50):5.2f}  p95 {pct(values, 95):5.2f}  max {max(values):5.2f}"


def audit(path, show_rows):
    with open(path, newline="", encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    print(f"{path}: {len(rows)} ticks")
    if not rows:
        return
    prev = None
    groups = {"standing": {}, "moving": {}, "a hitch": {}}
    ticks = sorted(float(r["dt"]) for r in rows if r.get("dt") not in (None, ""))
    usual = ticks[len(ticks) // 2] if ticks else 0.0
    last_dt = None
    dts = []
    renders = []
    corrected = {"standing": [0, 0], "moving": [0, 0], "a hitch": [0, 0]}
    last_seen = {}
    for row in rows:
        try:
            dt = float(row["dt"])
            mesh = (float(row["meshX"]), float(row["meshY"]), float(row["meshZ"]))
        except (KeyError, ValueError):
            prev = None
            continue
        speed = 0.0
        if prev is not None and dt > 0:
            speed = norm(sub(mesh[:2], prev["mesh"][:2])) / dt
            renders.append(int(row["viewSeq"]) - prev["viewSeq"])
        state = "moving" if speed > 30.0 else "standing"
        # A tick past 1.6 times the usual one, or the tick after it: what no prediction from the last tick can know.
        if state == "moving" and usual > 0 and (dt > 1.6 * usual or (last_dt is not None and last_dt > 1.6 * usual)):
            state = "a hitch"
        last_dt = dt
        dts.append(dt * 1000.0)
        if row["goals"] == "1":
            corrected[state][0] += 1
            corrected[state][1] += 1 if row["stepCorrected"] == "1" else 0
        g = groups[state]
        for side in "lr":
            drawn, goal, carried, ctl = (vec(row, side + w) for w in ("Drawn", "Goal", "Carried", "Ctl"))
            if drawn is None or goal is None or carried is None:
                last_seen.pop(side, None)
                continue
            seen = sub(drawn, goal)
            g.setdefault(side + " seen", []).append(norm(seen) * 100)
            g.setdefault(side + " frame", []).append(norm(sub(carried, goal)) * 100)
            g.setdefault(side + " writer", []).append(norm(sub(drawn, carried)) * 100)
            if ctl is not None:
                g.setdefault(side + " latency", []).append(norm(sub(ctl, goal)) * 100)
            if side in last_seen:
                g.setdefault(side + " jitter", []).append(norm(sub(seen, last_seen[side])) * 100)
            last_seen[side] = seen
            if show_rows and side == "r":
                print(f"  t {float(row['t']):7.3f} dt {dt * 1000:5.1f} ms v {speed:6.1f} u/s step {row['stepUnits']:>6} "
                      f"{'C' if row['stepCorrected'] == '1' else ' '} seen ({seen[0] * 100:+6.2f}, {seen[1] * 100:+6.2f}, {seen[2] * 100:+6.2f}) cm "
                      f"frame {norm(sub(carried, goal)) * 100:5.2f} writer {norm(sub(drawn, carried)) * 100:5.2f}")
        prev = {"mesh": mesh, "viewSeq": int(row["viewSeq"])}
    if dts:
        print(f"  ticks: {stats(dts)} ms; renders per tick: " + ", ".join(
            f"{k}: {renders.count(k)}" for k in sorted(set(renders))))
    for state, g in groups.items():
        n, c = corrected[state]
        if not g:
            continue
        print(f"  {state} ({n} ticks with goals, {c} solved in the goals' frame):")
        for key in sorted(g):
            print(f"    {key:10s} {stats(g[key])} cm  ({len(g[key])})")


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not args:
        print(__doc__)
        return 2
    for path in args:
        audit(path, "--rows" in sys.argv)
    return 0


if __name__ == "__main__":
    sys.exit(main())
