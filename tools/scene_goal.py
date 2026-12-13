# SPDX-License-Identifier: MIT
"""Check first-walk package support before scoring LE2's early goal releases.

See docs/scene-goal.md. The exact dynamic target need not be a package node.
"""
import argparse
import json
import math
from pathlib import Path
import runpy
import sys

HERE = Path(__file__).resolve().parent
Nav = runpy.run_path(str(HERE / 'scene-reach.py'))['Nav']
RADIUS, RISE = 250, 120  # AiWalk.cpp NavPointNear, cm


def load_graph(path, game, package):
    with path.open(encoding='utf-8-sig') as stream:
        records = [json.loads(line) for line in stream if line.strip()]
    if not records or records[-1]['kind'] != 'summary' or any(r.get('game') != game for r in records):
        raise ValueError('Wrong game or missing navigation summary')
    summary = records[-1]
    packages = {r['package'].casefold() for r in records if r['kind'] == 'package'}
    if package.casefold() not in packages:
        raise ValueError('Scene package absent from navigation scan')
    nav = Nav(records)
    if not nav.nodes or len(nav.nodes) != summary['navPoints'] or summary['failed']:
        raise ValueError('Incomplete navigation scan. Include --with-nodes')
    return nav, summary


def anchors(nav, point):
    """Keep isolated nodes for availability. Only directed floor edges prove a path."""
    if len(point) != 3 or not all(map(math.isfinite, point)):
        raise ValueError('Invalid navigation point')
    near = sorted((math.dist(n['at'][:2], point[:2]), key) for key, n in nav.nodes.items()
                  if abs(n['at'][2] - point[2]) <= RISE)
    return [(d, key) for d, key in near if d <= RADIUS], round(near[0][0], 2) if near else None


def support(nav, start, goal, region=None):
    starts, nearest_start = anchors(nav, start)
    ends, nearest_goal = anchors(nav, goal)
    routes = []
    for last, end in ends:
        distances, _ = nav.to_goal(end)
        for first, begin in starts:
            if begin not in distances or not (nav.edges.get(begin) or nav.reverse.get(begin)):
                continue
            routes.append((first+distances[begin]+last, begin, end, distances[begin]))
    status = ('no start anchor' if not starts else 'no goal anchor' if not ends else
              'disconnected' if not routes else 'connected')
    result = dict(start=start, goal=goal, nearestStartCm=nearest_start, nearestGoalCm=nearest_goal,
                  startAnchors=len(starts), goalAnchors=len(ends), connectedPairs=len(routes),
                  status=status, earlyRelease=None if not starts else not routes)
    if region:
        # Bound a round 34 cm chest section by inscribed and circumscribed squares.
        # This tests occupancy at the exact request, not whether a walk can end nearby.
        half = 34 / math.sqrt(2)
        inner = region.sweep(goal, goal, (half, half, 0))
        outer = region.sweep(goal, goal)
        result['endpoint'] = dict(innerHit=bool(inner), outerHit=bool(outer))
        result['withEndpoint'] = None if not starts else not routes or bool(inner)
    if routes:
        total, begin, end, length = min(routes)
        result.update(startNode=begin, goalNode=end, floorCm=round(length, 2), withLegsCm=round(total, 2))
        if region:
            # Optional diagnostic only. Straight-line attachments are not baked reach specs.
            for name, a, b in [('firstLeg', start, nav.nodes[begin]['at']),
                               ('lastLeg', nav.nodes[end]['at'], goal)]:
                hit = region.sweep(a, b)
                result[name] = dict(clear=not hit, hitCm=round(hit['cm'], 2) if hit else None)
    return result


def forecast(nav, plan, region=None):
    """Only forecast inputs. Never consume world samples, command events or retry projections."""
    if region and region.info != plan['environment']:
        raise ValueError('Geometry does not match the forecast region')
    predictions = {}
    for tag, actions in plan['walks'].items():
        if not actions or actions[0]['kind'] != 'walk goal':
            raise ValueError('Expected an initial walk goal')
        predictions[tag] = support(nav, plan['cast'][tag]['at'], actions[0]['at'], region)
    return predictions


def score(predictions, replay):
    """A retry or refused precise step identifies early release. A stall alone does not."""
    scores = {}
    for tag, prediction in predictions.items():
        events = replay['actors'].get(tag, {}).get('commandReplay', {}).get('events', [])
        observed = None
        if (not replay['unmapped'] and len(events) > 1 and events[0]['kind'] == 'walk goal'
                and all(abs(a-b) <= 1 for a, b in zip(events[0]['at'], prediction['goal'], strict=True))):
            # Components round to whole cm in both the forecast and logged command.
            if events[1]['kind'] in ('retry', 'refused'):
                observed = True
            elif events[1]['kind'] in ('arrived', 'stalled'):
                observed = False
        guess = prediction['earlyRelease']
        scores[tag] = dict(earlyRelease=observed, correct=None if None in (guess, observed) else guess == observed)
        if 'withEndpoint' in prediction:
            tested = prediction['withEndpoint']
            scores[tag]['withEndpointCorrect'] = None if None in (tested, observed) else tested == observed
    return scores


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('context', type=Path)
    parser.add_argument('--nav', required=True, type=Path)
    parser.add_argument('--geometry', type=Path)
    parser.add_argument('--score', action='store_true')
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    data = json.loads(args.context.read_bytes())
    plan = data['plan']
    nav, summary = load_graph(args.nav, data['game'], plan['nearby']['package'])
    region = None
    if args.geometry:
        sys.path.insert(0, str(HERE))
        from scene_geometry import Region
        region = Region(args.geometry, data['game'])
    result = dict(game=data['game'], scene=data['scene'], graph=summary, predictions=forecast(nav, plan, region))
    if args.score:
        if data['game'] != 'LE2':
            raise ValueError('Early release labels require LE2')
        result['scores'] = score(result['predictions'], data)
    text = json.dumps(result, indent=2, allow_nan=False)
    if args.out:
        with args.out.open('x', encoding='utf-8') as stream:
            stream.write(text + '\n')
    else:
        print(text)


if __name__ == '__main__':
    main()
