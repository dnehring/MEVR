# SPDX-License-Identifier: MIT
"""Reads `mevr armik trace` CSVs (game/HandsTrace) for the forearm's twist (research/14 "The forearm's twist", lane WRIST1):
per arm, the hand's angle on its forearm (degrees from the neutral grip), the roll arm IK added to the animation's, what each
twist bone took and what the wrist joint kept, summarised by second of the trace; the sweep's worst step from one tick to the
next (a flip shows as a jump of about a turn); and the animation's own shares: how far each twist bone's authored roll follows
the hand's across the trace (a least-squares slope of AnimTwistK on AnimHandTwist, unwrapped).

    python tools/wrist-audit.py <hands-trace.csv> [...] [--every 1.0] [--holds]

--holds: one line per arm with the held rolls of tools/le2-halcyon-run/wrist.ps1's plan (trace seconds, the replay starting
about 0.6 s after the trace: roll 0 at 3-5, +90 at 7.5-10, -80 at 13.5-16, the sweep from 18): the hand's angle, the roll added
and what the wrist joint kept, and the sweep's largest added roll and wrist roll.
"""
import csv
import math
import sys


def unwrap(values):
    out, last = [], None
    for v in values:
        if last is not None:
            v += 360.0 * round((last - v) / 360.0)
        out.append(v)
        last = v
    return out


def slope(xs, ys):
    n = len(xs)
    if n < 10:
        return None, None
    mx, my = sum(xs) / n, sum(ys) / n
    sxx = sum((x - mx) ** 2 for x in xs)
    if sxx < 1e-6:
        return None, math.sqrt(sxx / n)
    return sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sxx, math.sqrt(sxx / n)


def number(row, key):
    text = row.get(key, "")
    try:
        return float(text) if text != "" else None
    except ValueError:
        return None


HOLDS = (("0", 3.0, 5.0), ("+90", 7.5, 10.0), ("-80", 13.5, 16.0))


def holds(path, rows):
    print(f"{path}: the held rolls")
    for side, name in (("l", "left"), ("r", "right")):
        parts = []
        for label, a, b in HOLDS:
            sel = [r for r in rows if a <= float(r["t"]) < b and number(r, side + "TwistAdded") is not None]
            if not sel:
                parts.append(f"{label}: -")
                continue
            mean = lambda k: sum(number(r, side + k) for r in sel) / len(sel)
            parts.append(f"{label}: hand {mean('TwistHand'):.0f} added {mean('TwistAdded'):.0f} wrist {mean('TwistWrist'):.0f}")
        sweep = [r for r in rows if float(r["t"]) >= 18.0 and number(r, side + "TwistAdded") is not None]
        added = max([abs(number(r, side + "TwistAdded")) for r in sweep] or [0.0])
        wrist = max([abs(number(r, side + "TwistWrist")) for r in sweep] or [0.0])
        parts.append(f"sweep: added up to {added:.0f}, wrist up to {wrist:.0f}")
        print(f"  {name}: " + "; ".join(parts))


def audit(path, every, hold_summary=False):
    with open(path, newline="") as f:
        rows = list(csv.DictReader(f))
    print(f"{path}: {len(rows)} rows")
    if not rows or "rTwistAdded" not in rows[0]:
        print("  no twist columns (a trace from before the forearm's twist)")
        return
    if hold_summary:
        holds(path, rows)
        return
    for side, name in (("l", "left"), ("r", "right")):
        measured = [r for r in rows if number(r, side + "TwistAdded") is not None]
        if not measured:
            print(f"  {name}: not measured")
            continue
        print(f"  {name}: {len(measured)} ticks measured")
        print("     t   hand  animated  added  twist1  twist2  wrist")
        bucket, start = [], None
        for r in measured + [None]:
            t = float(r["t"]) if r else None
            if r is not None and (start is None or t - start < every):
                start = t if start is None else start
                bucket.append(r)
                continue
            if bucket:
                mean = lambda k: sum(number(b, side + k) for b in bucket) / len(bucket)
                print(f"  {start:5.1f} {mean('TwistHand'):6.0f} {mean('TwistAnimated'):8.0f} {mean('TwistAdded'):6.0f} "
                      f"{mean('Twist1'):7.0f} {mean('Twist2'):7.0f} {mean('TwistWrist'):6.0f}")
            bucket, start = ([r], t) if r else ([], None)
        hand = [number(r, side + "TwistHand") for r in measured]
        wrist = [number(r, side + "TwistWrist") for r in measured]
        steps = [abs(b - a) for a, b in zip(hand, hand[1:])]
        print(f"  {name}: the hand's angle {min(hand):.0f}..{max(hand):.0f} deg, its largest step between ticks {max(steps or [0]):.1f} deg; "
              f"the roll left at the wrist joint up to {max(abs(w) for w in wrist):.0f} deg")
        anim_hand = unwrap([number(r, side + "AnimHandTwist") for r in measured])
        for k in (1, 2):
            bone = unwrap([number(r, f"{side}AnimTwist{k}") for r in measured])
            s, spread = slope(anim_hand, bone)
            if s is None:
                print(f"  {name}: the animation's ElbowTwist{k} share: the hand's authored roll hardly varied "
                      f"({spread if spread is not None else 0:.1f} deg rms): no slope")
            else:
                print(f"  {name}: the animation's ElbowTwist{k} follows {s:.2f} of the hand's authored roll "
                      f"(over {spread:.1f} deg rms of it)")


def main():
    every = 1.0
    hold_summary = False
    paths = []
    args = sys.argv[1:]
    i = 0
    while i < len(args):
        if args[i] == "--holds":
            hold_summary = True
            i += 1
            continue
        if args[i] == "--every":
            every = float(args[i + 1])
            i += 2
            continue
        paths.append(args[i])
        i += 1
    if not paths:
        print(__doc__)
        return 2
    for path in paths:
        audit(path, every, hold_summary)
    return 0


if __name__ == "__main__":
    sys.exit(main())
