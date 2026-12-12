# SPDX-License-Identifier: MIT
"""Summarize frozen formation predictions without changing parameters or fitting observations."""
import argparse
import json
import math
from pathlib import Path
import statistics
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from scene_formation import along, unique


FROZEN = dict(placementMs=2000, speedCmS=45, stopCm=85, clearanceCm=68)


def describe(errors):
    if not errors:
        return None
    return dict(medianCm=round(statistics.median(errors), 2), peakCm=round(max(errors), 2),
                lastCm=round(errors[-1], 2))


def summarize(report, recording):
    if any(report.get(k) != v for k,v in FROZEN.items()):
        raise ValueError('Changed forecast assumptions')
    obs = recording['observation']
    if obs['mode'] != 'world' or obs['digest'] != report['world'] or report['game'] != recording['game']:
        raise ValueError('Forecast and world recording differ')
    foot = obs['foot']
    x,y = foot['player'][:2]
    dx,dy = foot['eyes'][0]-x,foot['eyes'][1]-y
    frames = [(f['ms'], unique(f['people'])) for f in obs['frames']
              if f['held'] and f['ms'] >= FROZEN['placementMs']]
    if not frames:
        raise ValueError('No held samples inside scoring window')
    actors = {}
    squad = [m['tag'].casefold() for m in foot['squad']]
    for tag in dict.fromkeys([*squad,*report['detours']]):
        points = [(t,cast[tag]['at'][:2]) for t,cast in frames if tag in cast and not cast[tag]['hidden']]
        stats = dict(samples=len(points), bound=tag in report['detours'], squad=tag in squad)
        actors[tag] = stats
        if not points:
            continue
        start = points[0][1]
        stats.update(firstMs=points[0][0], lastMs=points[-1][0],
                     maxExcursionCm=round(max(math.dist(start,p) for _,p in points),2))
        if not stats['bound']:
            continue
        straight = report['paths'].get(tag,report['detours'][tag])
        for field,keys in [('paths',straight),('detours',report['detours'][tag])]:
            errors = [math.dist(at,along(keys,(ms-FROZEN['placementMs'])/1000)[:2])
                      for ms,at in points] if keys else []
            stats[field] = describe(errors)
        stats['predictedTravelCm'] = round(math.dist(straight[0][1:3],straight[-1][1:3]),2)
    openings = [i['detail'].split('opening ',1)[1].split(' (',1)[0] for i in obs['interventions']
                if i['kind']=='opening' and 'opening ' in i['detail']]
    return dict(scene=report['scene'], game=report['game'], world=obs['digest'], cinema=report['cinema'],
                player=foot['player'], viewOffsetXY=[dx,dy], heldSamples=len(frames),
                opening=report['opening'], loggedOpenings=openings, shape=report['shape'], commands=report['commands'],
                roster=report['roster'], unbound=report['unboundSquad'], actors=actors)


def batch(pairs):
    rows = [summarize(report, recording) for report,recording in pairs]
    if len({r['world'] for r in rows}) != len(rows):
        raise ValueError('Repeated world recording')
    return dict(assumptions=FROZEN, cases=rows)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--case',type=Path,nargs=2,action='append',required=True,metavar=('FORECAST','WORLD'))
    parser.add_argument('--out',type=Path,required=True)
    args = parser.parse_args()
    result = batch((json.loads(a.read_bytes()),json.loads(b.read_bytes())) for a,b in args.case)
    with args.out.open('x',encoding='utf8') as out:
        json.dump(result,out,indent=2,allow_nan=False)
