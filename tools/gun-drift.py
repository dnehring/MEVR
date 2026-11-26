# SPDX-License-Identifier: MIT
"""Judges a mounted gun's drift from a `mevr mountgun bodytrace` CSV (research/le3-mounted-guns.md section 16).

    python tools/gun-drift.py <gun-body-....csv> [--hold 90] [--head 2] [--sweep 60] [--sweep-hz 0.25] [--regrabs 3] [--idle 5] [--json out.json]

The trace is tools/le2-halcyon-run/mounted-gun-drift.ps1's: the hands closed on the grips, held still for --hold seconds, swept
for --sweep, still 20 s, each hand let go and taken again --regrabs times, still 20 s, let go. The manning's start is read from the
trace (the first tick a hand holds the gun); every phase is placed from it. Printed, per still phase: how far the gun's aim (yaw,
pitch: the grips' model and the drawn grip sockets' bearing from the gun actor), the eyes (in the gun actor's frame), the body
(pelvis and head against the eyes) and the drawn fists (against the drawn grip sockets) moved from the phase's first second to
its last, and their creep per minute; across phases, where each still phase's aim and eyes settled against the first one's; for
the sweep, the aim at each pass of its centre (the hands back where they began) against the first pass.

A drift is a change with the hands and the head still: what the player would see as the gun or the view creeping.
"""
import csv
import json
import math
import sys


def vec(row, name):
    return (float(row[name + "X"]), float(row[name + "Y"]), float(row[name + "Z"]))


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def length(v):
    return math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])


def valid(v):
    return any(abs(c) > 1e-3 for c in v)


def wrap(d):
    while d > 180.0:
        d -= 360.0
    while d < -180.0:
        d += 360.0
    return d


def to_gun(row, p):
    """A world point in the gun actor's frame (its place, its yaw), units."""
    g = vec(row, "gun")
    yaw = math.radians(float(row["gunActorYaw"]) * 360.0 / 65536.0)
    d = sub(p, g)
    c, s = math.cos(yaw), math.sin(yaw)
    return (c * d[0] + s * d[1], -s * d[0] + c * d[1], d[2])


def socket_bearing(row):
    """The drawn grips' bearing from the gun actor (degrees, world yaw): the drawn gun's swing as the game shows it."""
    l, r = vec(row, "lsock"), vec(row, "rsock")
    if not (valid(l) and valid(r)):
        return None
    mid = ((l[0] + r[0]) / 2, (l[1] + r[1]) / 2)
    g = vec(row, "gun")
    return math.degrees(math.atan2(mid[1] - g[1], mid[0] - g[0]))


def measures(row, upm):
    """Each tick's quantities: angles in degrees, places in cm."""
    eye = vec(row, "eye")
    m = {
        "yaw": float(row["gunYaw"]),
        "pitch": float(row["gunPitch"]),
        "eyeInGun": tuple(c / upm * 100.0 for c in to_gun(row, eye)),
        "pelvisFromEye": tuple(c / upm * 100.0 for c in sub(vec(row, "pelvis"), eye)),
        "headFromEye": tuple(c / upm * 100.0 for c in sub(vec(row, "head"), eye)),
    }
    b = socket_bearing(row)
    m["drawnBearing"] = b
    for side, s in (("l", "lsock"), ("r", "rsock")):
        fist, sock = vec(row, side + "fist"), vec(row, s)
        m[side + "Fist"] = length(sub(fist, sock)) / upm * 100.0 if valid(fist) and valid(sock) else None
        grip, handle = vec(row, side + "grip"), vec(row, side + "handle")
        m[side + "GripToHandle"] = length(sub(grip, handle)) / upm * 100.0 if valid(grip) and valid(handle) else None
    return m


def window(rows, t0, t1):
    return [r for r in rows if t0 <= float(r["t"]) <= t1]


def mean(xs):
    xs = [x for x in xs if x is not None]
    return sum(xs) / len(xs) if xs else None


def mean_vec(vs):
    vs = [v for v in vs if v is not None]
    if not vs:
        return None
    return tuple(sum(v[i] for v in vs) / len(vs) for i in range(3))


def settle(rows, upm, t0, t1):
    """The phase's mean quantities over [t0, t1]."""
    ms = [measures(r, upm) for r in window(rows, t0, t1)]
    if not ms:
        return None
    return {
        "ticks": len(ms),
        "yaw": mean(m["yaw"] for m in ms),
        "pitch": mean(m["pitch"] for m in ms),
        "drawnBearing": mean(m["drawnBearing"] for m in ms),
        "eyeInGun": mean_vec(m["eyeInGun"] for m in ms),
        "pelvisFromEye": mean_vec(m["pelvisFromEye"] for m in ms),
        "headFromEye": mean_vec(m["headFromEye"] for m in ms),
        "lFist": mean(m["lFist"] for m in ms),
        "rFist": mean(m["rFist"] for m in ms),
        "lGripToHandle": mean(m["lGripToHandle"] for m in ms),
        "rGripToHandle": mean(m["rGripToHandle"] for m in ms),
    }


def change(a, b):
    """b against a: angles in degrees, places in cm."""
    out = {}
    for k in ("yaw", "pitch", "drawnBearing", "lFist", "rFist", "lGripToHandle", "rGripToHandle"):
        if a.get(k) is not None and b.get(k) is not None:
            out[k] = wrap(b[k] - a[k]) if k in ("yaw", "drawnBearing") else b[k] - a[k]
    for k in ("eyeInGun", "pelvisFromEye", "headFromEye"):
        if a.get(k) is not None and b.get(k) is not None:
            out[k] = length(sub(b[k], a[k]))
    return out


def fmt(c):
    parts = []
    names = {"yaw": "aim yaw", "pitch": "aim pitch", "drawnBearing": "drawn grips' bearing", "eyeInGun": "eyes in the gun's frame",
             "pelvisFromEye": "pelvis to the eyes", "headFromEye": "head to the eyes", "lFist": "left fist to its grip",
             "rFist": "right fist to its grip", "lGripToHandle": "left controller to its handle", "rGripToHandle": "right controller to its handle"}
    for k, v in c.items():
        unit = "deg" if k in ("yaw", "pitch", "drawnBearing") else "cm"
        parts.append(f"{names[k]} {v:+.3f} {unit}" if unit == "deg" or k.endswith(("Fist", "Handle")) else f"{names[k]} {v:.3f} {unit}")
    return "; ".join(parts)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    args = sys.argv[1:]

    def opt(name, default):
        return float(args[args.index(name) + 1]) if name in args else default

    hold, sweep, hz, regrabs = opt("--hold", 90.0), opt("--sweep", 60.0), opt("--sweep-hz", 0.25), int(opt("--regrabs", 3))
    head_cycles = int(opt("--head", 0))
    head = head_cycles * 25.0  # the head alone: 60 left, 60 right, 40 down, a lean, level; 5 s each
    rows = list(csv.DictReader(open(args[0], newline="")))
    upm = 100.0
    held = [r for r in rows if r.get("held") == "1"]
    if not held:
        print("gun drift: no tick with a hand on the gun: the grab didn't happen (see the run's console.txt)")
        return 1
    tm = float(held[0]["t"])  # the manning: the hold phase's start (the replay's `both` segment)
    phases = {
        "hold": (tm + 3.0, tm + hold - 0.5),
        "after the head": (tm + hold + head - 4.0, tm + hold + head - 0.5) if head > 0 else None,
        "after sweep": (tm + hold + head + sweep + 2.0, tm + hold + head + sweep + 19.0),
        "after regrabs": (tm + hold + head + sweep + 20.0 + regrabs * 10.0 + 2.0, tm + hold + head + sweep + 20.0 + regrabs * 10.0 + 19.0),
    }
    report = {"mannedAtS": tm, "phases": {}, "sweep": {}, "regrabs": []}
    print(f"gun drift: {len(rows)} ticks; manned at {tm:.2f} s; {len(held)} ticks held")
    first = None
    for name, span in phases.items():
        if span is None:
            continue
        t0, t1 = span
        a, b = settle(rows, upm, t0, t0 + 1.0), settle(rows, upm, t1 - 1.0, t1)
        whole = settle(rows, upm, t0, t1)
        if not (a and b and whole):
            print(f"  {name}: no ticks in {t0:.1f}-{t1:.1f} s")
            continue
        c = change(a, b)
        minutes = max(1e-6, (t1 - t0 - 1.0) / 60.0)
        yaws = [measures(r, upm)["yaw"] for r in window(rows, t0, t1)]
        eyes = [measures(r, upm)["eyeInGun"] for r in window(rows, t0, t1)]
        spread_eye = max(length(sub(e, whole["eyeInGun"])) for e in eyes)
        print(f"  {name} ({t0:.1f}-{t1:.1f} s, {whole['ticks']} ticks): over {t1 - t0 - 1.0:.0f} s {fmt(c)}")
        print(f"      aim yaw range {max(yaws) - min(yaws):.4f} deg, creep {c.get('yaw', 0.0) / minutes:+.4f} deg/min; the eyes within "
              f"{spread_eye:.3f} cm of their mean; fists {whole['lFist']:.2f} / {whole['rFist']:.2f} cm from the drawn grips"
              if whole['lFist'] is not None and whole['rFist'] is not None else
              f"      aim yaw range {max(yaws) - min(yaws):.4f} deg, creep {c.get('yaw', 0.0) / minutes:+.4f} deg/min; the eyes within {spread_eye:.3f} cm")
        entry = {"from": t0, "to": t1, "change": c, "yawRange": max(yaws) - min(yaws), "yawCreepPerMin": c.get("yaw", 0.0) / minutes,
                 "eyeSpreadCm": spread_eye, "settled": whole}
        if first is None:
            first = whole
        else:
            entry["againstHold"] = change(first, whole)
            print(f"      against the first hold: {fmt(entry['againstHold'])}")
        report["phases"][name] = entry
    # The head alone (hands still): each look's settled aim, eyes against the gun and fists against the first hold's.
    looks = ["60 left", "60 right", "40 down", "a lean 15 cm ahead, 10 right", "level"]
    report["head"] = []
    if head > 0 and first is not None:
        worst = {}
        for c in range(head_cycles):
            for j, name in enumerate(looks):
                t0 = tm + hold + c * 25.0 + j * 5.0
                w = settle(rows, upm, t0 + 1.0, t0 + 4.8)
                if not w:
                    continue
                d = change(first, w)
                d.pop("eyeInGun", None)  # the head moved: the eyes move in the gun's frame by design
                d.pop("headFromEye", None)
                d.pop("pelvisFromEye", None)
                report["head"].append({"cycle": c + 1, "look": name, "change": d})
                for k, v in d.items():
                    worst[k] = max(worst.get(k, 0.0), abs(v))
        print(f"  the head alone, {head_cycles} cycles of {', '.join(looks)} (hands still): the largest change against the first hold: "
              + "; ".join(f"{k} {v:.4f}" for k, v in worst.items()))
        report["headWorst"] = worst
    hold = hold + head  # the sweep and what follows come after the head's phase
    # The sweep's passes of its centre (the hands where they began, moving right): the aim there each period, interpolated to the
    # pass's exact time between the two ticks around it (the hands cross the centre at ~14 deg/s of the gun: a tick's 33 ms is
    # half a degree). The target (where the hands want the gun, before the slew) depends only on where the hands are: a drift of
    # the mapping from hands to aim shows in it; the aim's lag behind the target is the slew's.
    period = 1.0 / hz if hz > 0 else 0.0
    passes = []

    def at(t, key):
        for a, b in zip(rows, rows[1:]):
            ta, tb = float(a["t"]), float(b["t"])
            if ta <= t <= tb and tb > ta:
                f = (t - ta) / (tb - ta)
                va, vb = float(a[key]), float(b[key])
                return va + (vb - va) * f
        return None

    def hands_lateral(t):
        """The two controllers' midpoint in the gun actor's frame (cm) at time t (interpolated)."""
        for a, b in zip(rows, rows[1:]):
            ta, tb = float(a["t"]), float(b["t"])
            if ta <= t <= tb and tb > ta:
                f = (t - ta) / (tb - ta)
                pa = [to_gun(a, vec(a, g)) for g in ("lgrip", "rgrip")]
                pb = [to_gun(b, vec(b, g)) for g in ("lgrip", "rgrip")]
                mid = [((pa[0][i] + pa[1][i]) / 2) * (1 - f) + ((pb[0][i] + pb[1][i]) / 2) * f for i in range(3)]
                return tuple(c / upm * 100.0 for c in mid)
        return None

    if period > 0:
        k = 0
        while (k + 1.0) * period <= sweep:
            for side, phase in (("right", 0.25), ("left", 0.75)):  # the sweep's turning points: the hands still for a moment
                t = tm + hold + (k + phase) * period
                y, tg = at(t, "gunYaw"), at(t, "targetYaw")
                if y is not None and tg is not None:
                    passes.append({"t": t, "side": side, "yaw": y, "target": tg, "pitch": at(t, "gunPitch"), "hands": hands_lateral(t)})
            k += 1
    if passes:
        out = {}
        for side in ("right", "left"):
            ps = [p for p in passes if p["side"] == side]
            if not ps:
                continue
            y0, g0, h0 = ps[0]["yaw"], ps[0]["target"], ps[0]["hands"]
            dy = [wrap(p["yaw"] - y0) for p in ps]
            dg = [wrap(p["target"] - g0) for p in ps]
            dh = [length(sub(p["hands"], h0)) for p in ps if p["hands"] and h0]
            print(f"  sweep, {len(ps)} turns at the {side}: the hands within {max(dh) if dh else 0:.3f} cm of the first's place; the "
                  f"hands' wanted aim against the first {min(dg):+.4f}..{max(dg):+.4f} deg (last {dg[-1]:+.4f}); the aim {min(dy):+.4f}.."
                  f"{max(dy):+.4f} deg (last {dy[-1]:+.4f}); aim {ps[0]['yaw']:+.2f} deg there")
            out[side] = {"turns": ps, "targetSpread": max(dg) - min(dg), "lastTarget": dg[-1], "yawSpread": max(dy) - min(dy),
                         "lastYaw": dy[-1], "handsMaxCm": max(dh) if dh else None}
        report["sweep"] = out
    # Each regrab: the aim just before a hand let go against just after it held again.
    base = tm + hold + sweep + 20.0
    for i in range(regrabs):
        for j, side in enumerate(("left", "right")):
            t_off = base + i * 10.0 + j * 5.0
            before = settle(rows, upm, t_off - 0.6, t_off - 0.1)
            after = settle(rows, upm, t_off + 3.5, t_off + 4.5)
            if before and after:
                c = change(before, after)
                report["regrabs"].append({"hand": side, "at": t_off, "change": c})
                print(f"  regrab {i + 1} {side}: {fmt(c)}")
    # The let-go: both hands off for the last 6 s + --idle (a gun that keeps the player, or releaseLeaves 0, idles): where the
    # gun points from 1 s after the let-go to the end, against just before it.
    idle = opt("--idle", 5.0)
    t_go = tm + hold + sweep + 20.0 + regrabs * 10.0 + 20.0
    before = settle(rows, upm, t_go - 1.0, t_go - 0.2)
    idle_rows = [r for r in window(rows, t_go + 1.0, t_go + 6.0 + idle - 0.5) if r["seated"] == "1"]
    if before and idle_rows:
        ys = [float(r["gunYaw"]) for r in idle_rows]
        ps = [float(r["gunPitch"]) for r in idle_rows]
        bs = [b for b in (socket_bearing(r) for r in idle_rows) if b is not None]
        print(f"  idle after the let-go ({len(idle_rows)} ticks still manned, {float(idle_rows[0]['t']):.1f}-{float(idle_rows[-1]['t']):.1f} s): "
              f"aim yaw {min(ys) - before['yaw']:+.4f}..{max(ys) - before['yaw']:+.4f} deg, pitch {min(ps) - before['pitch']:+.4f}.."
              f"{max(ps) - before['pitch']:+.4f} deg against the hold before; the drawn grips' bearing range "
              f"{(max(bs) - min(bs)) if bs else 0:.4f} deg")
        report["idle"] = {"ticks": len(idle_rows), "yawRange": [min(ys) - before["yaw"], max(ys) - before["yaw"]],
                          "pitchRange": [min(ps) - before["pitch"], max(ps) - before["pitch"]],
                          "drawnBearingRange": (max(bs) - min(bs)) if bs else None}
    elif before:
        print("  idle after the let-go: the gun was left (no ticks manned after the let-go: the shut-down)")
    if "--json" in args:
        with open(args[args.index("--json") + 1], "w") as f:
            json.dump(report, f, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
