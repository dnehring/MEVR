# SPDX-License-Identifier: MIT
"""Replays a scene trail (the owner's play of a first-person scene, %LOCALAPPDATA%\\MEVR\\scene-trails\\*.json, written by
game/SequelContinuity.inc) through the root lock's held anchor, so a fix to the lock is checked against the owner's own play in a
second, with no game (the owner, 2026-12-10: "how can you more quickly validate whether your fix is working?").

A root lock (engine/ScenePose, ik::inertial::StepRootLock) holds a body whose animation's pelvis jumped far off its pawn at its
anchor until the pelvis comes back. Each held stretch of a person (the drawn pelvis farther than --held-cm from the pawn) is
replayed three ways, and each says how far the drawn body moved in the world beyond the pawn's own moves:
  recorded  what the owner saw (the trail's drawn pelvis);
  before    the anchor fixed in the pawn's frame (the lock before 0a298a31): the body swings round the pawn as it turns;
  after     the anchor kept at its world place across each turn (ik::inertial::KeepAnchorOnTurn since 0a298a31, mirrored here
            in the horizontal plane: the C++ test TestAnchorKeptOnTurn pins the same rule).
A stretch is an `arc` when the recorded body moved more than --arc-cm and the `before` model explains it (the bug as played), `held`
when it stayed put (a trail from a build with the fix), else `moved` (something else moved it: read the trail's events).

  python tools/scene-trail-replay.py latest [--scene norcr0_debriefing] [--json] [--fail-on-arc]
  python tools/scene-trail-replay.py <trail.json> [...]
"""
from __future__ import annotations

import argparse
import glob
import json
import math
import os
import sys

TRAILS = os.path.join(os.environ.get('LOCALAPPDATA', ''), 'MEVR', 'scene-trails')


def to_world(x, y, yaw, px, py):
    a = math.radians(yaw)
    return x + px * math.cos(a) - py * math.sin(a), y + px * math.sin(a) + py * math.cos(a)


def to_local(x, y, yaw, wx, wy):
    a = math.radians(yaw)
    dx, dy = wx - x, wy - y
    return dx * math.cos(a) + dy * math.sin(a), -dx * math.sin(a) + dy * math.cos(a)


def keep_anchor_on_turn(anchor, before, now):
    """KeepAnchorOnTurn: the anchor's world place under the pawn's old frame, moved by the pawn's translation, read back in the
    new frame (`before`/`now`: (x, y, yaw))."""
    wx, wy = to_world(*before, *anchor)
    return to_local(*now, wx + now[0] - before[0], wy + now[1] - before[1])


def held_runs(rows, held_cm):
    """Contiguous rows whose drawn pelvis is farther than held_cm from the pawn (rows with missing values end a run)."""
    run = []
    for r in rows:
        ok = len(r) >= 7 and all(v is not None for v in r[:7]) and math.hypot(r[5], r[6]) > held_cm
        if ok:
            run.append(r)
        elif run:
            yield run
            run = []
    if run:
        yield run


def replay_run(run):
    t0, x0, y0, _, yaw0, px0, py0 = run[0][:7]
    start = to_world(x0, y0, yaw0, px0, py0)
    fixed = (px0, py0)
    kept = (px0, py0)
    prev = (x0, y0, yaw0)
    turned = 0.0
    drift = {'recorded': 0.0, 'before': 0.0, 'after': 0.0}
    for r in run[1:]:
        t, x, y, _, yaw, px, py = r[:7]
        now = (x, y, yaw)
        kept = keep_anchor_on_turn(kept, prev, now)
        turned += abs((yaw - prev[2] + 180.0) % 360.0 - 180.0)
        prev = now
        expect = (start[0] + x - x0, start[1] + y - y0)  # where the held body is when it only follows the pawn's moves
        for key, point in (('recorded', to_world(x, y, yaw, px, py)), ('before', to_world(x, y, yaw, *fixed)),
                           ('after', to_world(x, y, yaw, *kept))):
            drift[key] = max(drift[key], math.dist(point, expect))
    return dict(start=t0, seconds=round(run[-1][0] - t0, 2), rows=len(run), heldCm=round(math.hypot(px0, py0)),
                turnedDeg=round(turned), **{k: round(v) for k, v in drift.items()})


def verdict(r, arc_cm):
    if r['recorded'] <= arc_cm:
        return 'held'
    if abs(r['recorded'] - r['before']) <= max(25.0, 0.25 * r['recorded']):
        return 'arc'
    return 'moved'


def replay(trail: dict, held_cm=300.0, arc_cm=50.0, min_rows=3):
    out = []
    for p in trail.get('people', []):
        for run in held_runs(p.get('rows', []), held_cm):
            if len(run) < min_rows:
                continue
            r = replay_run(run)
            r['who'] = p.get('name', '?')
            r['verdict'] = verdict(r, arc_cm)
            out.append(r)
    return out


def resolve(target, scene):
    if target != 'latest':
        return [target]
    files = sorted(glob.glob(os.path.join(TRAILS, '*.json')), key=os.path.getmtime)
    if scene:
        files = [f for f in files if scene.lower() in os.path.basename(f).lower()]
    return files[-1:]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('trails', nargs='+', help="trail files, or 'latest' (newest in %%LOCALAPPDATA%%\\MEVR\\scene-trails)")
    ap.add_argument('--scene', help="with 'latest': the newest trail whose name contains this")
    ap.add_argument('--held-cm', type=float, default=300.0)
    ap.add_argument('--arc-cm', type=float, default=50.0)
    ap.add_argument('--json', action='store_true')
    ap.add_argument('--fail-on-arc', action='store_true', help='exit 1 when a recorded stretch is an arc')
    args = ap.parse_args(argv)
    files = [f for t in args.trails for f in resolve(t, args.scene)]
    if not files:
        print(f'scene-trail-replay: no trail ({TRAILS})', file=sys.stderr)
        return 2
    arcs = 0
    report = []
    for f in files:
        with open(f, encoding='utf-8') as stream:
            runs = replay(json.load(stream), args.held_cm, args.arc_cm)
        arcs += sum(r['verdict'] == 'arc' for r in runs)
        report.append(dict(trail=os.path.basename(f), held=runs))
        if args.json:
            continue
        print(f'== {os.path.basename(f)}: {len(runs)} held stretch(es)')
        for r in runs:
            print(f"  {r['who']}: held {r['heldCm']} cm off its pawn for {r['seconds']} s from t={r['start']}, pawn turned "
                  f"{r['turnedDeg']} deg; the body moved: recorded {r['recorded']} cm, before-fix model {r['before']} cm, "
                  f"after-fix model {r['after']} cm -> {r['verdict']}")
    if args.json:
        print(json.dumps(report, indent=2))
    return 1 if args.fail_on_arc and arcs else 0


if __name__ == '__main__':
    sys.exit(main())
