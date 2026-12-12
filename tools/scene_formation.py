# SPDX-License-Identifier: MIT
"""Predict one opening formation from a cinema reference and a pre-dialogue roster."""
import argparse
import json
import math
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scene_director
from scene_observer import windows
from scene_motion import one


def unique(rows):
    result = {}
    for row in rows:
        tag = row['tag'].casefold()
        if not tag or tag == 'none' or tag in result:
            raise ValueError('Missing or ambiguous actor tag')
        if len(row['at']) != 3 or not all(math.isfinite(v) for v in row['at']):
            raise ValueError('Invalid pawn position')
        result[tag] = row
    return result


def request(cinema, foot, graph, placement_ms):
    """Deliberately has no world frames, intervention messages or recorded destinations."""
    if cinema['observation']['mode'] != 'cinema' or not foot:
        raise ValueError('Need cinema staging and pre-dialogue positions')
    if not (0 <= foot['playerAgeMs'] <= 5000) or (foot['squad'] and not 0 <= foot['ageMs'] <= 5000):
        raise ValueError('Stale foot or roster')
    if len(foot['player']) != 3 or not all(math.isfinite(v) for v in foot['player']):
        raise ValueError('Invalid player position')
    first = windows(cinema)[0]
    if not first[0]['ms'] <= placement_ms <= first[-1]['ms']:
        raise ValueError('Placement outside first observed entry')
    frame = max((f for f in first if f['ms'] <= placement_ms), key=lambda f:f['ms'])
    cast = unique(frame['people'])
    squad = unique(foot['squad'])
    owner = one((k for k,v in cast.items() if v['id'] == frame['owner']), 'visible owner')
    if owner == 'player' or cast[owner]['hidden'] or 'player' not in cast:
        raise ValueError('Need distinct owner and player')
    speakers = [s.casefold() for s in graph['speakers']]
    if len(set(speakers)) != len(speakers):
        raise ValueError('Ambiguous graph speakers')
    if not foot.get('eyes') or len(foot['eyes']) != 3 or not all(math.isfinite(v) for v in foot['eyes']):
        raise ValueError('Missing on-foot view')
    data = dict(id=graph['name'], start=foot['player'], footEyes=foot['eyes'], mark=cast['player']['at'], entry=frame['entry'],
                owner=dict(id=-1, at=cast[owner]['at'], yaw=cast[owner]['yaw'], speakerIndex=-1),
                graph=dict(entries=graph['entries'], replyEntries=[r['entries'] for r in graph['replies']]), people=[])
    tags = {-1:owner}
    for tag in dict.fromkeys([*squad, *cast]):
        if tag in ('player',owner) or tag not in cast or cast[tag]['hidden']:
            continue
        actor = cast[tag]
        ident = len(tags)
        tags[ident] = tag
        row = dict(id=ident, at=actor['at'], yaw=actor['yaw'], squad=tag in squad)
        if tag in speakers:
            row['speakerIndex'] = speakers.index(tag)
        if tag in squad:
            if type(squad[tag]['party']) is not bool:
                raise ValueError('Need party classification')
            row.update(foot=squad[tag]['at'], party=squad[tag]['party'], floor=True, inScene=True)
        data['people'].append(row)
    return data, tags, sorted(set(squad)-set(tags.values()))


def predict(exe, data):
    with tempfile.TemporaryDirectory() as directory:
        src, dst = (Path(directory)/n for n in ('request','response'))
        src.write_text(json.dumps(data,allow_nan=False)+'\n', encoding='utf8')
        subprocess.run([str(exe.resolve()),str(src),str(dst)],check=True,capture_output=True,timeout=30)
        result = json.loads(dst.read_bytes())
    if result.get('error') or result['id'] != data['id']:
        raise ValueError('Invalid predictor response')
    return result


def position(spot, elapsed, speed, stop):
    a,b = spot['from'],spot['at']
    length = math.dist(a[:2],b[:2])
    if not spot['walk'] or not length:
        return a
    travel = min(max(0,length-stop),max(0,elapsed-spot['delayS'])*speed)
    return [a[i]+(b[i]-a[i])*travel/length for i in range(2)]+[a[2]]


def path(spot, speed, stop):
    start = spot['from']
    keys = [[0,*start]]
    if spot['walk']:
        seconds = max(0,math.dist(start[:2],spot['at'][:2])-stop)/speed
        if seconds > 0:
            end = spot['delayS']+seconds
            keys.extend([[spot['delayS'],*start],[end,*position(spot,end,speed,stop)]])
    return keys


def around_player(keys, player, speed, radius):
    """Alternate path around one standing pawn. Other blockers and the navmesh are unknown."""
    if not radius or len(keys) < 3:
        return keys
    (_,x,y,z), (delay,*_), (_,u,v,_) = keys
    if abs(z-player[2]) > 180:
        return keys
    a,b = complex(x-player[0],y-player[1]),complex(u-player[0],v-player[1])
    d = b-a
    if not d:
        return keys
    closest = a+d*min(1,max(0,-(a*d.conjugate()).real/abs(d)**2))
    if abs(closest) >= radius:
        return keys
    if abs(b) <= radius or abs(a) < 1e-6:
        return None
    # Both tangents, following the circumference between contacts. For an
    # initial overlap the first step separates the cylinders radially.
    options = []
    for side in (1,-1):
        begin = math.atan2(a.imag,a.real)+side*math.acos(min(1,radius/abs(a)))
        end = math.atan2(b.imag,b.real)-side*math.acos(radius/abs(b))
        sweep = (side*(end-begin))%math.tau
        steps = max(1,math.ceil(sweep/math.radians(5)))
        points = [radius*complex(math.cos(t),math.sin(t)) for t in
                  (begin+side*sweep*i/steps for i in range(steps+1))]
        result = keys[:2]
        prev = a
        for p in points+[b]:
            distance = abs(prev-p)
            if distance > 1e-6:
                result.append([result[-1][0]+distance/speed,player[0]+p.real,player[1]+p.imag,z])
            prev = p
        options.append(result)
    return min(options,key=lambda route:route[-1][0])


def along(keys, elapsed):
    for start,end in zip(keys,keys[1:]):
        if elapsed < end[0]:
            t = (elapsed-start[0])/(end[0]-start[0])
            return [a+t*(b-a) for a,b in zip(start[1:],end[1:])]
    return keys[-1][1:]


def score(cinema, world, result, tags, placement_ms, speed, stop, radius=0):
    if (cinema['game'],cinema['scenes']) != (world['game'],world['scenes']) or world['observation']['mode'] != 'world':
        raise ValueError('Need same-scene world observation')
    left,right = windows(cinema),windows(world)
    if [a[0]['entry'] for a in left] != [a[0]['entry'] for a in right]:
        raise ValueError('Different observed routes')
    if not (math.isfinite(speed) and speed > 0 and math.isfinite(stop) and stop >= 0 and
            math.isfinite(radius) and radius >= 0):
        raise ValueError('Invalid motion assumptions')
    scores = []
    targets = {tags[s['id']]:s for s in result['spots'] if 'restore' in s}
    for s in result['spots']:
        if s.get('owner'):
            targets[tags[s['id']]] = dict(s, **{'from':s['at']})
    targets['player'] = {'from':result['place'],'at':result['place'],'walk':False}
    routes = {tag:around_player(path(s,speed,stop),result['place'],speed,radius) for tag,s in targets.items()}
    for span in right:
        row = dict(entry=span[0]['entry'], actors={})
        for tag,spot in targets.items():
            distances = []
            curve = []
            for f in span:
                if not f['held'] or f['ms'] < placement_ms:
                    continue
                actor = unique(f['people']).get(tag)
                if not actor or actor['hidden']:
                    continue
                elapsed = (f['ms']-placement_ms)/1000
                at = actor['at'][:2]
                def gap(p):
                    return math.dist(p[:2], at)
                distances.append([gap(spot['from']),gap(spot['at']),gap(position(spot,elapsed,speed,stop))])
                if routes[tag]:
                    curve.append(gap(along(routes[tag],elapsed)))
            if distances:
                row['actors'][tag] = dict(samples=len(distances),
                    **{key:round(statistics.median(values),2) for key,values in zip(
                        ('restoreOnlyCm','instantGoalCm','motionCm'),zip(*distances))},
                    peakMotionCm=round(max(d[2] for d in distances),2),
                    detourCm=round(statistics.median(curve),2) if curve else None,
                    peakDetourCm=round(max(curve),2) if curve else None)
        scores.append(row)
    if not any(r['actors'] for r in scores):
        raise ValueError('No held samples after placement')
    return scores,routes


def goal_check(result, world):
    """Only check unique commands. A detour or a second walker needs explicit actor binding."""
    actual = [row['at'] for row in world['observation']['interventions'] if row['kind']=='walk goal']
    plans = [spot['at'] for spot in result['spots'] if spot['walk'] and 'restore' in spot]
    return dict(predicted=len(plans),logged=len(actual),
                singleGoalXYCm=round(math.dist(actual[0][:2],plans[0][:2]),2) if len(actual)==len(plans)==1 else None)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ('cinema','world','poses','out'):
        p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--exe',type=Path,default=Path('build-trilogy/Release/mevr-scene-predict.exe'))
    p.add_argument('--placement-ms',type=int,required=True)
    p.add_argument('--speed-cm-s',type=float,required=True)
    p.add_argument('--stop-cm',type=float,required=True)
    p.add_argument('--clearance-cm',type=float,default=0,help='compare a detour around the player cylinder')
    a = p.parse_args()
    cinema, world = [json.loads(f.read_bytes()) for f in (a.cinema,a.world)]
    name = cinema['scenes'][0]['conversation'].removeprefix('BioConversation ').casefold()
    graph = one((g for g in scene_director.records(a.poses,['conversation'])
                 if g['name'].casefold()==name and g['game']==cinema['game']), 'conversation')
    data,tags,unbound = request(cinema,world['observation']['foot'],graph,a.placement_ms)
    result = predict(a.exe,data)
    checks,routes = score(cinema,world,result,tags,a.placement_ms,a.speed_cm_s,a.stop_cm,a.clearance_cm)
    report = dict(game=cinema['game'], scene=name, cinema=cinema['observation']['digest'],
                  world=world['observation']['digest'], placementMs=a.placement_ms, speedCmS=a.speed_cm_s,
                  stopCm=a.stop_cm, assumptions=['level floor','mobile visible cast','no scripted tracks',
                  'first conversation','straight path','steady formation after placement'],
                  tags=tags, unboundSquad=unbound, inputs=data, opening=result['opening'],
                  roster='observed' if world['observation']['foot']['squad'] else 'empty or unavailable',
                  paths={tags[s['id']]:path(s,a.speed_cm_s,a.stop_cm) for s in result['spots'] if 'restore' in s},
                  clearanceCm=a.clearance_cm, detours=routes,
                  viewer=result.get('viewer'), shape=result['shape'], spots=result['spots'], checks=checks,
                  commands=goal_check(result,world))
    with a.out.open('x',encoding='utf8') as out:
        json.dump(report,out,allow_nan=False,indent=2)
    print(result['opening'],result['shape'],tags,'unbound',unbound)


if __name__ == '__main__':
    main()
