# SPDX-License-Identifier: MIT
"""Summarize frozen formation predictions without changing parameters or fitting observations."""
import argparse
from collections import Counter
from html import escape
import json
import math
from pathlib import Path
import statistics
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from scene_formation import along, unique
from scene_observer import windows


FROZEN = dict(placementMs=2000, speedCmS=45, stopCm=85, clearanceCm=68)


def describe(errors):
    if not errors:
        return None
    return dict(medianCm=round(statistics.median(errors), 2), peakCm=round(max(errors), 2),
                lastCm=round(errors[-1], 2))


def destinations(report, observations):
    """Count exact initial XY destinations, including duplicates, without assigning predicted actors by proximity."""
    requested = Counter(tuple(s['at'][:2]) for s in report['spots'] if 'restore' in s and s['walk'])
    first = {}
    later = 0
    for event in observations:
        if event['kind'] != 'walk goal':
            continue
        actor, sep, _ = event['detail'].partition(' walks ')
        if not sep or not actor:
            raise ValueError('Unidentified AI command')
        if actor in first:
            later += 1
        else:
            first[actor] = tuple(event['at'][:2])
    logged = Counter(first.values())
    return dict(initialActors=len(first), exactXY=sum((requested & logged).values()), subsequent=later,
                unmatchedPredicted=list((requested-logged).elements()), unmatchedLogged=list((logged-requested).elements()))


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
                offsetBearingDeg=round(math.degrees(math.atan2(dy,dx)),1) if dx or dy else None,
                opening=report['opening'], loggedOpenings=openings, shape=report['shape'], commands=report['commands'],
                destinations=destinations(report,obs['interventions']),
                roster=report['roster'], unbound=report['unboundSquad'], actors=actors)


def short_opening(cinema, recording):
    """Keep unsupported openings in the denominator without altering forecast timing."""
    obs = recording['observation']
    if (cinema['game'],cinema['scenes'],cinema['observation']['mode'],obs['mode']) != (
            recording['game'],recording['scenes'],'cinema','world'):
        raise ValueError('Mismatched short opening')
    left,right = windows(cinema),windows(recording)
    if not left or not right or left[0][0]['entry'] != right[0][0]['entry']:
        raise ValueError('Different first entry')
    if len(left)<2 or left[1][0]['ms']>FROZEN['placementMs']:
        raise ValueError('No evidence of an early entry transition')
    return dict(game=cinema['game'],scene=cinema['scenes'][0]['conversation'].removeprefix('BioConversation '),
                world=obs['digest'],cinema=cinema['observation']['digest'],unscored='short opening',
                nextEntryMs=left[1][0]['ms'],entry=left[0][0]['entry'],
                commands=sum(e['kind']=='walk goal' for e in obs['interventions']))


def batch(pairs, short=()):
    rows = [summarize(report, recording) for report,recording in pairs]
    rows.extend(short_opening(cinema,recording) for cinema,recording in short)
    if len({r['world'] for r in rows}) != len(rows):
        raise ValueError('Repeated world recording')
    return dict(assumptions=FROZEN, cases=rows)


def review(rows):
    """Private, self-contained comparison table. Keep individual takes and misses visible."""
    page = ['''<!doctype html><meta charset="utf-8"><title>Formation validation</title>
<style>
body{max-width:1080px;margin:4vw auto;padding:0 2em;background:#101821;color:#e4eef9;font:16px system-ui}
h1,h2{color:#85e2d2}h2{margin-top:2em;font-size:1.15em}p{color:#b1c7db;line-height:1.6}
table{width:100%;border-collapse:collapse;background:#152431}th,td{text-align:right;padding:.65em;border-bottom:1px solid #354659}
th:first-child,td:first-child{text-align:left}th{font-size:.86em;color:#b1c7db}b{color:#ffc486}
</style><h1>Formation validation</h1>
<p>Frozen model · 2 s opening · 45 cm/s speed · 85 cm stop distance · 68 cm clearance</p>
<p>All distances are horizontal centimetres. Excursion measures the farthest observed position from the first scored sample.
Errors cover visible samples during the hold from 2 s onward. The last sample may still be moving.
Bearing describes the player-to-eye offset in world XY, not tracked gaze. Initial destinations are
compared as a group without checking actor assignment. A dash means unavailable.</p>''']
    for i,case in enumerate(rows,1):
        page.append(f'<h2>{i} · {escape(case["game"])} · {escape(case["scene"].split(".")[0])}</h2>')
        if case.get('unscored'):
            page.append(f'<b>Unscored · E{case["entry"]} had already ended by {case["nextEntryMs"]} ms. '
                        f'The placement sample requires the first entry at 2000 ms. Logged AI goals {case["commands"]}.</b>')
            continue
        c,d = case['commands'],case['destinations']
        bearing = '—' if case['offsetBearingDeg'] is None else f'{case["offsetBearingDeg"]}°'
        page.append(f'<p>Start {escape(str(case["player"]))} · View offset {escape(str(case["viewOffsetXY"]))} · '
                    f'Bearing {bearing} · {case["heldSamples"]} held samples<br>Opening {escape(case["opening"])} · '
                    f'Logged {escape(", ".join(case["loggedOpenings"]) or "unknown")} · '
                    f'Predicted squad walks {c["predicted"]} · Logged AI goals {c["logged"]}<br>'
                    f'Initial AI walkers {d["initialActors"]} · Exact XY destinations {d["exactXY"]} · Later commands {d["subsequent"]}</p>')
        if case['unbound'] or case['roster'] != 'observed':
            page.append('<b>Check roster · '+escape(', '.join(case['unbound']) or case['roster'])+'</b>')
        page.append('<table><tr><th>Actor</th><th>Samples</th><th>Excursion</th><th>Predicted travel</th>'
                    '<th>Straight peak</th><th>Detour peak</th><th>Detour median</th><th>Detour last</th></tr>')
        for tag,s in case['actors'].items():
            a,b = s.get('paths') or {},s.get('detours') or {}
            cells = [s['samples'],s.get('maxExcursionCm'),s.get('predictedTravelCm'),a.get('peakCm'),
                     b.get('peakCm'),b.get('medianCm'),b.get('lastCm')]
            page.append('<tr><td>'+escape(tag)+'</td>'+''.join('<td>'+escape(str(v))+'</td>' if v is not None
                         else '<td>—</td>' for v in cells)+'</tr>')
        page.append('</table>')
    return '\n'.join(page)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--case',type=Path,nargs=2,action='append',required=True,metavar=('FORECAST','WORLD'))
    parser.add_argument('--short-opening',type=Path,nargs=2,action='append',default=[],metavar=('CINEMA','WORLD'))
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--html',type=Path)
    args = parser.parse_args()
    def read_pairs(paths):
        return ((json.loads(a.read_bytes()),json.loads(b.read_bytes())) for a,b in paths)
    result = batch(read_pairs(args.case),read_pairs(args.short_opening))
    with args.out.open('x',encoding='utf8') as out:
        json.dump(result,out,indent=2,allow_nan=False)
    if args.html:
        with args.html.open('x',encoding='utf8') as out:
            out.write(review(result['cases']))
