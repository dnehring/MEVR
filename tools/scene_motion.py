# SPDX-License-Identifier: MIT
"""Compare a tagged actor's trail with an explicit transition on the authored line clock."""
import argparse
import bisect
import html
import json
import math
from pathlib import Path
import statistics
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scene_director as director


def one(rows, what):
    rows = list(rows)
    if len(rows) != 1:
        raise ValueError(f'Expected one {what}, found {len(rows)}')
    return rows[0]


def transition(path, game, conversation, entry, tag):
    name = conversation.removeprefix('BioConversation ').casefold()
    def records(kind):
        return (r for r in director.records(path, [kind]) if r.get('game') == game)

    graph = one((r for r in records('conversation') if r['name'].casefold() == name), 'graph')
    if not 0 <= entry < len(graph['entries']):
        raise ValueError('Unknown entry')
    node = graph['entries'][entry].get('exportId')
    line = one((r for r in records('line') if node and r['node'] == node
                and r['conversation'].casefold() == name), 'line')
    key = one((k for track in line['gestures'] if not track.get('disabled')
               and (track.get('actor') or '').casefold() == tag.casefold()
               for k in track['keys'] if not k.get('invalid') and k.get('weight', 1) > 0), 'actor key')
    return transition_curve(key, records('anim'))


def transition_curve(key, animations):
    if (not key.get('transSet') or not key.get('trans') or key.get('rate') != 1 or key.get('weight') != 1
            or key.get('gesture') or any(key.get(k) for k in ('startOffset', 'endOffset', 'chain', 'dynSets'))):
        raise ValueError('Requires a simple, full-weight transition at native rate')
    clip = one((r for r in animations if r['set'].casefold() == key['transSet'].casefold()
                and r['seq'].casefold() == key['trans'].casefold()), 'transition clip')
    if clip.get('rotationOnly') is not False or clip.get('rateScale') != 1:
        raise ValueError('Unsupported translation or rate policy')
    if clip['frames'] < 2 or clip['step'] < 1:
        raise ValueError('Invalid clip sampling')
    frames = list(range(0, clip['frames'], clip['step']))
    if frames[-1] != clip['frames']-1:
        frames.append(clip['frames']-1)
    if len(clip['pelvis']) != 3*len(frames) or len(frames) < 2 or clip['fps'] <= 0:
        raise ValueError('Incomplete pelvis curve')
    return dict(clip=clip['seq'], curve=[(key['t']+f/clip['fps'], z)
                                         for f, z in zip(frames, clip['pelvis'][2::3])])


def fastest_vertical(points):
    """Greatest absolute vertical speed between adjacent samples, retaining its direction."""
    a, b = max(zip(points, points[1:]), key=lambda pair: abs(
        (pair[1][1]-pair[0][1])/(pair[1][0]-pair[0][0])))
    return dict(start=round(a[0], 4), end=round(b[0], 4),
                cmPerS=round((b[1]-a[1])/(b[0]-a[0]), 1))


def compare(trail, scene, entry, tag, curve):
    """No temporal fitting, smoothing, or inference of head motion from the pelvis."""
    if not tag.strip() or len(curve) < 2 or curve[0][0] < 0 or any(
            b[0] <= a[0] for a, b in zip(curve, curve[1:])):
        raise ValueError('Requires an explicit actor tag and increasing clip clock')
    person = one((p for p in trail['people'] if p['scene'] == scene
                  and (p.get('tag') or '').casefold() == tag.casefold()), 'tagged actor')
    if not person.get('name') or sum(p['scene'] == scene and p['name'] == person['name']
                                     for p in trail['people']) != 1:
        raise ValueError('Ambiguous event actor')
    lines = [r for r in trail['lines'] if r['scene'] == scene]
    idx = one((i for i, r in enumerate(lines) if r['entry'] == entry), 'line onset')
    start = lines[idx]['t']
    end = lines[idx+1]['t'] if idx+1 < len(lines) else 0.001
    columns = trail['columns']
    rows = [dict(zip(columns, row, strict=True)) for row in person['rows']]
    times, z = zip(*curve)
    samples = []
    for row in rows:
        t = row['t'] - start
        if not (start <= row['t'] < end and times[0] <= t <= times[-1]):
            continue
        if not all(isinstance(row.get(k), (int, float)) and math.isfinite(row[k])
                   for k in ('pelvisZ', 'headZ', 'x', 'y', 'z')):
            raise ValueError('Missing body coordinates')
        if row['entry'] != entry or (samples and (row['cut'] != samples[-1]['cut']
                                                or not 0 < t-samples[-1]['t'] <= .3)):
            raise ValueError('Entry boundary, dip or missing samples')
        j = min(len(times)-1, bisect.bisect_right(times, t))
        ref = z[j-1]+(z[j]-z[j-1])*(t-times[j-1])/(times[j]-times[j-1])
        samples.append(dict(t=round(t, 4), authored=round(ref, 2), pelvis=row['pelvisZ'], head=row['headZ'],
                            pawn=[row[k] for k in 'xyz'], cut=row['cut']))
    if len(samples) < 3 or samples[0]['t']-times[0] > .3 or times[-1]-samples[-1]['t'] > .3:
        raise ValueError('Trail does not cover the full transition')
    jumps = [dict(t=round(e['t']-start, 3), detail=e['detail'], kind=e['what'])
             for e in trail['events'] if e['scene'] == scene and start <= e['t'] < end
             and times[0] <= e['t']-start <= times[-1] and e['entry'] == entry
             and e['who'] == person['name'] and e['what'] in ('pose-jump', 'jump out of sight')]
    return dict(blend=trail['poseBlend'], samples=samples, jumps=jumps,
                fastestPelvis=fastest_vertical([(r['t'], r['pelvis']) for r in samples]),
                pelvisMaeCm=round(statistics.mean(abs(r['pelvis']-r['authored']) for r in samples), 2),
                pawnRangeCm=round(max(math.dist(samples[0]['pawn'], r['pawn']) for r in samples), 2))


def render(report):
    parts = ['<!doctype html><meta charset="utf-8"><title>Motion comparison</title>',
             '<style>body{background:#101922;color:#edf4fa;margin:3% auto;width:90%;max-width:1000px;'
             'font:16px system-ui}svg{background:#172634;width:100%}text{fill:#cedae5;font-size:13px}</style>',
             '<h1>Motion on the dialogue clock</h1>', html.escape(report['clip']),
             '<p>Height in cm relative to the mesh, by seconds since entry. '
             '<b style="color:#ecbe63">Authored pelvis</b> · <b style="color:#52dbc4">Recorded pelvis</b> · '
             '<b style="color:#c8abff">Recorded head</b>. Vertical marks show pose warnings. Hover for details.</p>']
    fields = [('authored','#ecbe63'), ('pelvis','#52dbc4'), ('head','#c8abff')]
    heights = [s[k] for run in report['runs'] for s in run['samples'] for k, _ in fields]
    base = min(0, math.floor(min(heights)/50)*50)
    top = max(50, math.ceil(max(heights)/50)*50)
    def x(t):
        return 50+810*t/report['curve'][-1][0]
    def y(h):
        return 220-200*(h-base)/(top-base)
    peak = report['fastestAuthored']
    parts.append(f"<p>Fastest authored vertical movement from {peak['start']} to {peak['end']} s "
                 f"({peak['cmPerS']} cm/s). Negative means downward. An overlap alone cannot clear a warning.</p>")
    for run in report['runs']:
        peak = run['fastestPelvis']
        parts.append(f"<h2>{html.escape(run['source'])} · blending {'on' if run['blend'] else 'off'}</h2>"
                     f"<p>Mean absolute pelvis height error {run['pelvisMaeCm']} cm · "
                     f"Maximum pawn displacement {run['pawnRangeCm']} cm<br>"
                     f"Fastest recorded pelvis movement from {peak['start']} to {peak['end']} s "
                     f"({peak['cmPerS']} cm/s) · {len(run['jumps'])} warnings</p><svg viewBox='0 0 900 260'>")
        for h in range(base, top+1, 50):
            parts.append(f'<text x="6" y="{y(h)}">{h}</text><path stroke="#35495a" d="M50 {y(h)}h810"/>')
        for i in range(int(report['curve'][-1][0])+1):
            parts.append(f'<text x="{x(i)}" y="244">{i}s</text>')
        for field, color in fields:
            points = ' '.join(f"{x(r['t']):.1f},{y(r[field]):.1f}" for r in run['samples'])
            parts.append(f'<polyline points="{points}" stroke="{color}" fill="none" stroke-width="2"/>')
        for event in run['jumps']:
            parts.append(f"""<path stroke="#fa8573" stroke-width="3" d="M{x(event['t'])} 10v210">
<title>{html.escape(event['kind']+' '+event['detail'])}</title></path>""")
        parts.append('</svg>')
    return ''.join(parts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--poses', type=Path, required=True)
    parser.add_argument('--entry', type=int, required=True)
    parser.add_argument('--tag', required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('trails', nargs='+', type=Path)
    a = parser.parse_args()
    report = None
    for path in a.trails:
        trail = json.loads(path.read_bytes())
        if trail.get('kind') != 'mevr-scene-trail' or trail.get('version') != 2:
            parser.error('Expected a version 2 scene trail')
        scene = trail['ended']
        name = one((r['conversation'] for r in trail['scenes'] if r['scene'] == scene), 'scene')
        if report is None:
            report = dict(game=trail['game'], conversation=name, entry=a.entry, tag=a.tag, runs=[],
                          **transition(a.poses, trail['game'], name, a.entry, a.tag))
        if (trail['game'], name) != (report['game'], report['conversation']):
            parser.error('Different game or conversation')
        result = compare(trail, scene, a.entry, a.tag, report['curve'])
        report['runs'].append(dict(source=path.name, **result))
        print(path.name, len(result['jumps']), 'events, pelvis MAE', result['pelvisMaeCm'], 'cm')
    report['fastestAuthored'] = fastest_vertical(report['curve'])
    data = json.dumps(report, allow_nan=False, indent=2)
    page = render(report)
    a.out.mkdir(parents=True, exist_ok=False)
    (a.out/'motion.json').write_text(data, encoding='utf8')
    (a.out/'motion.html').write_text(page, encoding='utf8')


if __name__ == '__main__':
    main()
