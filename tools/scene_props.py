# SPDX-License-Identifier: MIT
"""Check paired head directions against nearby static props and authored gesture tracks."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import sys

import numpy as np

if __name__ == '__main__':
    sys.path.insert(0, str(Path(__file__).resolve().parent))
import scene_director as director
import scene_gaze as gaze
import scene_observer as observer
from scene_geometry import Region


def contacts(region, person, distance, degrees):
    """Central ray plus eight sensitivity probes. Each ray stops at its first collision."""
    origin = np.asarray(person['worldHead'], dtype=float)
    axis = np.asarray(person['faceForward'], dtype=float)
    if not 0 < distance or not 0 < degrees < 90 or not np.linalg.norm(axis):
        raise ValueError('Invalid prop probe')
    axis = axis / np.linalg.norm(axis)
    right = np.cross(axis, [0,0,1] if abs(axis[2])<0.99 else [1,0,0])
    right /= np.linalg.norm(right)
    up = np.cross(axis, right)
    angle = math.radians(degrees)
    def cast(direction):
        hit = region.trace(origin, origin + distance * direction)
        if not hit:
            return None
        return hit['file'], hit['component'], hit['asset']
    direct = cast(axis)
    nearby = {direct}
    for t in np.arange(8)*math.pi/4:
        radial = math.cos(t)*right + math.sin(t)*up
        nearby.add(cast(math.cos(angle)*axis + math.sin(angle)*radial))
    return direct, nearby - {None}


def gestures(path, game, name, tag, owner):
    graphs, lines = [], {}
    for row in director.records(path, ['conversation','line']):
        if row['game'] != game:
            continue
        if row['kind']=='conversation' and row['name'].casefold()==name:
            graphs.append(row)
        elif row['kind']=='line' and row['conversation'].casefold()==name:
            lines.setdefault(row['node'], []).append(row)
    if len(graphs)!=1:
        raise ValueError('Need a unique matching conversation')
    roles = {tag}
    if owner:
        roles.add('owner')
    result = {}
    for i,node in enumerate(graphs[0]['entries']):
        matches = lines.get(node.get('exportId'), [])
        if len(matches)!=1:
            continue
        result[i] = [dict(startSet=g.get('startSet'),startPose=g.get('startPose'),
                          changes=[{k:key.get(k) for k in ('t','poseSet','pose','gesture','trans')}
                                   for key in g['keys'] if not key.get('invalid') and key.get('weight',1)>0])
                     for g in matches[0]['gestures'] if not g.get('disabled')
                     and (g.get('actor') or '').casefold() in roles]
    return result


def compare(cinema, world, poses, region, tag, distance=150, degrees=5):
    report = gaze.compare(cinema,world)
    if any('asset' not in m[0] for m in region.meshes):
        raise ValueError('Rescan geometry with static asset identities')
    tag = tag.casefold()
    owner = all(any(a['tag'].casefold()==tag and a['id']==f.get('owner') for a in f['people'])
                for trail in (cinema,world) for f in trail['observation']['frames'] if f['entry']>=0)
    name = report['scene'].removeprefix('BioConversation ').casefold()
    tracks = gestures(poses,report['game'],name,tag,owner)
    results = []
    for entry,left,right in zip(report['entries'],observer.windows(cinema),observer.windows(world)):
        samples = entry['actors'].get(tag,{}).get('gaze',[])
        row = dict(entry=entry['entry'],samples=0,tracks=tracks.get(entry['entry']))
        results.append(row)
        for mode,span in [('cinema',left),('world',right)]:
            actors = dict(observer.actors(span).get(tag,[]))
            central, sensitivity = Counter(), Counter()
            for sample in samples:
                if sample['faceDelta'] is None:
                    continue
                actor = actors[sample[mode+'EntryMs']]
                if mode=='cinema':
                    row['samples'] += 1
                hit, near = contacts(region,actor,distance,degrees)
                if hit:
                    central[hit] += 1
                sensitivity.update(near)
            row[mode] = [dict(file=k[0],component=k[1],asset=k[2],direct=central[k],anyProbe=sensitivity[k])
                         for k in sorted(sensitivity)]
    if not any(r['samples'] for r in results):
        raise ValueError('No paired head axes')
    return dict(game=report['game'],scene=report['scene'],actor=tag,owner=owner,rangeCm=distance,
                ringDegrees=degrees,entries=results,tracks=tracks)


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('cinema','world','poses','geometry','out'):
        parser.add_argument('--'+key,type=Path,required=True)
    parser.add_argument('--actor',required=True)
    parser.add_argument('--range-cm',type=float,default=150)
    parser.add_argument('--ring-degrees',type=float,default=5)
    args = parser.parse_args()
    cinema,world = (json.loads(path.read_bytes()) for path in (args.cinema,args.world))
    result = compare(cinema,world,args.poses,Region(args.geometry,cinema['game']),
                     args.actor,args.range_cm,args.ring_degrees)
    with args.out.open('x',encoding='utf8') as output:
        json.dump(result,output,indent=2,allow_nan=False)
