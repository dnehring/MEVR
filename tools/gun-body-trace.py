# SPDX-License-Identifier: MIT
"""Judges a `mevr mountgun bodytrace` CSV (game/MountedGun, research/le3-mounted-guns.md section 13: the body never leaves).

    python tools/gun-body-trace.py <gun-body-....csv> [--json out.json]

Each row is one mod tick of the body the player sees (the gun's driver while it is posed, else the player's pawn), in world
units: the eyes the body is posed for, eight bones, the controllers' grips and the gun's handles. It prints:
  - the transitions (the gun manned, left) and, across each, every bone's jump less the eyes' own motion (what the player's
    motion explains) against the same measure tick to tick on foot before (the baseline of the idle and the replay);
  - the drawn wrists against the controllers' grips (on foot, manned) and against the gun's handles while manned;
  - the 'Driving' blend's weight while manned (0: the on-foot tree, never the authored gunner pose);
  - the eyes across each transition (the view didn't move).
"""
import csv
import json
import math
import sys

BONES = ["head", "neck", "pelvis", "chest", "lwrist", "rwrist", "lankle", "rankle"]


def vec(row, name):
    return (float(row[name + "X"]), float(row[name + "Y"]), float(row[name + "Z"]))


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def length(v):
    return math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])


def valid(v):
    return any(abs(c) > 1e-3 for c in v)


def residual(a, b):
    """Each bone's motion from row a to row b less the eyes' motion (cm); the largest and which bone."""
    eye = sub(vec(b, "eye"), vec(a, "eye"))
    worst, which = 0.0, ""
    for bone in BONES:
        pa, pb = vec(a, bone), vec(b, bone)
        if not valid(pa) or not valid(pb):
            continue
        d = length(sub(sub(pb, pa), eye))
        if d > worst:
            worst, which = d, bone
    return worst, which


def stats(values):
    if not values:
        return None
    s = sorted(values)
    return {"n": len(s), "median": s[len(s) // 2], "p95": s[min(len(s) - 1, int(len(s) * 0.95))], "max": s[-1]}


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    rows = list(csv.DictReader(open(argv[1], newline="", encoding="utf-8")))
    if len(rows) < 3:
        print("too few rows")
        return 1
    out = {"rows": len(rows), "seconds": float(rows[-1]["t"])}
    # Transitions.
    trans = []
    for i in range(1, len(rows)):
        if rows[i]["seated"] != rows[i - 1]["seated"]:
            trans.append((i, "manned" if rows[i]["seated"] == "1" else "left"))
    out["transitions"] = []
    # The baseline: tick-to-tick residuals before the first transition (on foot, the idle and the replay's own motion).
    first = trans[0][0] if trans else len(rows)
    base = [residual(rows[i - 1], rows[i])[0] for i in range(1, first)]
    out["onFootTickResidualCm"] = stats(base)
    steady = [residual(rows[i - 1], rows[i])[0] for i in range(1, len(rows))
              if rows[i]["seated"] == "1" and rows[i - 1]["seated"] == "1" and rows[i]["posed"] == "1" and rows[i - 1]["posed"] == "1"]
    out["mannedTickResidualCm"] = stats(steady)
    for i, kind in trans:
        a, b = rows[i - 1], rows[i]
        # Across the transition (one tick) and over the 3 ticks either side (a one-tick delay of the pipeline shows there).
        one, bone = residual(a, b)
        lo, hi = max(0, i - 3), min(len(rows) - 1, i + 3)
        span = max(residual(rows[j - 1], rows[j])[0] for j in range(lo + 1, hi + 1))
        eyeMove = length(sub(vec(b, "eye"), vec(a, "eye")))
        whole, wholeBone = residual(rows[lo], rows[hi])
        out["transitions"].append({"t": float(b["t"]), "kind": kind, "tickResidualCm": round(one, 2), "bone": bone,
                                   "maxTickResidualWithin3Cm": round(span, 2), "residualOver6TicksCm": round(whole, 2),
                                   "wholeBone": wholeBone, "eyeMoveCm": round(eyeMove, 2),
                                   "posedAfter": b["posed"] == "1"})
    # Wrists against the grips and the handles.
    def wrist_gap(filterfn, target):
        gaps = {"l": [], "r": []}
        for row in rows:
            if not filterfn(row):
                continue
            for side, bone in (("l", "lwrist"), ("r", "rwrist")):
                w, g = vec(row, bone), vec(row, side + target)
                if valid(w) and valid(g):
                    gaps[side].append(length(sub(w, g)))
        return {k: stats(v) for k, v in gaps.items()}
    out["wristToGripOnFootCm"] = wrist_gap(lambda r: r["seated"] == "0", "grip")
    out["wristToGripMannedCm"] = wrist_gap(lambda r: r["seated"] == "1" and r["posed"] == "1", "grip")
    out["wristToHandleMannedCm"] = wrist_gap(lambda r: r["seated"] == "1" and r["posed"] == "1", "handle")
    # Section 14: the drawn fists on the gun's grips (the sockets as drawn; the handles where this tick's turn puts them) while a
    # hand is fully on its handle, and the body's motion while a hand glides on or off (its weight between 0 and 1).
    if "lfistX" in rows[0]:
        def fist_gap(target, full=True):
            gaps = {"l": [], "r": []}
            for row in rows:
                for side in ("l", "r"):
                    w = float(row[side + "weight"])
                    if (full and w < 0.999) or (not full and w <= 0.0):
                        continue
                    f, g = vec(row, side + "fist"), vec(row, side + target)
                    if valid(f) and valid(g):
                        gaps[side].append(length(sub(f, g)))
            return {k: stats(v) for k, v in gaps.items()}
        out["fistToSocketHeldCm"] = fist_gap("sock")
        out["fistToHandleHeldCm"] = fist_gap("handle")
        out["wristToSocketHeldCm"] = {}
        for side, bone in (("l", "lwrist"), ("r", "rwrist")):
            out["wristToSocketHeldCm"][side] = stats([length(sub(vec(r, bone), vec(r, side + "sock"))) for r in rows
                                                     if float(r[side + "weight"]) >= 0.999 and valid(vec(r, side + "sock"))])
        gliding = [residual(rows[i - 1], rows[i])[0] for i in range(1, len(rows))
                   if any(0.0 < float(rows[i][s + "weight"]) < 1.0 or 0.0 < float(rows[i - 1][s + "weight"]) < 1.0 for s in ("l", "r"))]
        out["glideTickResidualCm"] = stats(gliding)
        out["heldTicks"] = {s: sum(1 for r in rows if float(r[s + "weight"]) >= 0.999) for s in ("l", "r")}
    weights = [float(r["drivingWeight"]) for r in rows if r["seated"] == "1" and float(r["drivingWeight"]) >= 0.0]
    out["drivingWeightManned"] = stats(weights)
    out["mannedTicks"] = sum(1 for r in rows if r["seated"] == "1")
    out["posedTicks"] = sum(1 for r in rows if r["posed"] == "1")
    text = json.dumps(out, indent=1)
    print(text)
    if "--json" in argv:
        open(argv[argv.index("--json") + 1], "w", encoding="utf-8").write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
