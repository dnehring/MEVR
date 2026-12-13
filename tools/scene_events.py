# SPDX-License-Identifier: MIT
"""Independent formation scenarios and a separate command-conditioned motion replay."""
import argparse
import json
import math
from pathlib import Path
from html import escape
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scene_formation as formation
import scene_navigation as navigation
from scene_observer import extract, windows
from scene_sim import native
from scene_transfer import FROZEN, describe


def run(start, events, samples):
    """Integrate to each event before changing state. No sampled endpoints as inputs."""
    at = start
    target = None
    clock = 0
    state = 'held'
    trajectory = []
    timeline = []
    for event in sorted([*events, *(dict(ms=t, kind='sample') for t in samples)], key=lambda e:e['ms']):
        t, kind = event['ms'], event['kind']
        if t < clock or not math.isfinite(t):
            raise ValueError('Invalid motion time')
        if target is not None:
            spot = {'from':at, 'at':target, 'walk':True, 'delayS':0}
            at = formation.position(spot,(t-clock)/1000,FROZEN['speedCmS'],FROZEN['stopCm'])
            if math.dist(at[:2],target[:2]) <= FROZEN['stopCm']+1e-6:
                state = 'estimated stop'
        clock = t
        if kind == 'sample':
            trajectory.append(at)
            continue
        if kind == 'walk goal':
            target = event['at']
            state = 'walking'
        elif kind == 'retry':
            if target is None:
                raise ValueError('Retry without a request')
            state = 'retrying'
        elif kind in ('stalled','arrived','refused','obstructed'):
            if target is None:
                raise ValueError('Outcome without a request')
            state, target = kind, None
        elif kind == 'place':
            at, state, target = event['at'], 'held', None
        else:
            raise ValueError('Unknown motion event')
        timeline.append(dict(event, position=at, state=state))
    return trajectory, timeline


def changes(cinema, sample, actors):
    """Cinema pawn roots proxy requested marks. Skip hidden actors and transient player asks."""
    previous = {}
    anchor = since = None
    marks = []
    for frame in cinema['observation']['frames']:
        t = frame['ms']
        if t < sample:
            continue
        cast = formation.unique(frame['people'])
        for tag in actors:
            if tag not in cast or cast[tag]['hidden']:
                if tag == 'player':
                    anchor = None
                continue
            at = cast[tag]['at']
            if tag not in previous:
                previous[tag] = at
                continue
            if tag == 'player':
                # StepWantRest and the scene-place decision in SequelConversationWorld.
                if anchor is None or math.dist(at,anchor)>25:
                    anchor, since = at, t
                if t-since < 1000 or math.dist(previous[tag],at)<=150 or at==[0,0,0]:
                    continue
            elif at == previous[tag]:
                continue
            # The runtime tests rest every tick. The next cinema frame confirms
            # the interval, but the timer expires between recorded samples.
            if tag == 'player':
                marks.append(dict(ms=since+1000,confirmedMs=t,actor=tag,at=anchor))
            else:
                marks.append(dict(ms=t,actor=tag,at=at))
            previous[tag] = at
    return sorted(marks,key=lambda m:m['ms'])


def scenario(exe, cast, marks, blocked, region=None, walks=None):
    """Two visibility extremes, never a choice based on the observed outcome."""
    pin = cast['player']['at']
    ticks, decisions = [], []
    people = {k:dict(x=v['at'][0],y=v['at'][1],free=False,yaw=0,squad=v['squad']) for k,v in cast.items()}
    def replay():
        return native(exe,[dict(stageOnce=True,cast=people,ticks=ticks)])[0]
    placed = {}
    def position(who, ms):
        if who in placed:
            return placed[who]
        return run(cast[who]['at'],walks.get(who,[]),[ms])[0][0]
    for mark in marks:
        t, tag, at = mark['ms'], mark['actor'], mark['at']
        evidence = {}
        if tag=='player':
            facts = dict(distanceCm=math.dist(pin[:2],at[:2]), riseCm=at[2]-pin[2], floor=True,
                         sight=not blocked, guarded=False, people=0, local=False, recentBlack=False)
            if region:
                hit = region.trace(pin,at,64)
                floor = region.trace([*at[:2],at[2]+60],[*at[:2],at[2]-150])
                edges = region.crossings(pin,at)
                others = [position(k,t) for k in cast if k!='player']
                near = sum(math.dist(p[:2],at[:2])<=1000 and abs(p[2]-at[2])<=300 for p in others)
                facts.update(sight=hit is None, floor=floor is not None, people=min(24,near),
                             guarded=any(edge['touch'] for edge in edges))
                evidence = dict(origin=pin,hit=hit,floorHit=floor,crossings=edges,facts=facts)
            decision = native(exe,[dict(placement=facts)])[0]['current']
            if decision=='cut':
                pin = at
            decisions.append(dict(mark,decision=decision,**evidence))
        else:
            if not ticks or ticks[-1]['t'] != t/1000:
                ticks.append(dict(t=t/1000,x=pin[0],y=pin[1],marks=[]))
            if region:
                origin = position(tag,t)
                hit = region.trace(origin,at,50)
                blocked = hit is not None
                evidence = dict(origin=origin,hit=hit,fromRest=region.trace(cast[tag]['at'],at,50))
            ticks[-1]['marks'].append(dict(actor=tag,x=at[0],y=at[1],blocked=blocked))
            if region:
                # Accepted earlier placements change the next ray origin.
                decision = replay()[-1][tag]['restage']
                if decision=='a real move':
                    placed[tag] = at
                decisions.append(dict(mark,decision=decision,**evidence))
    if ticks and not region:
        rows = replay()
        by_time = {round(t['t']*1000):row for t,row in zip(ticks,rows,strict=True)}
        for mark in marks:
            if mark['actor']!='player':
                decisions.append(dict(mark,decision=by_time[mark['ms']][mark['actor']]['restage']))
    return sorted(decisions,key=lambda m:m['ms'])


def nearby(scan, game, name, owner, represented, package=None):
    """Hypothetical bystanders from the level's placed pawns. Never merge alternate starts."""
    starts, actors = set(), {}
    with scan.open(encoding='utf-8-sig') as source:
        for line in source:
            if '"pawn"' not in line and '"start"' not in line:
                continue
            row = json.loads(line)
            if row.get('game','LE1')!=game:
                continue
            level = (row.get('package') or '').casefold()
            if row.get('kind')=='start' and (row.get('conv') or '').casefold()==name.casefold() and level:
                starts.add(level)
            if row.get('kind')!='pawn' or not level:
                continue
            tag = (row.get('tag') or '').casefold()
            if tag in represented or tag.startswith('hench_') or not row.get('name'):
                continue
            at,yaw = row.get('at'),row.get('yaw')
            if not at or len(at)!=3 or yaw is None or not all(math.isfinite(v) for v in [*at,yaw]):
                continue
            distance = math.dist(owner,at)
            if distance>1200:
                continue
            key = (level,row['name'].casefold())
            actor = dict(name=row['name'],at=at,yaw=yaw,tag=tag,distanceCm=distance)
            if actors.setdefault(key,actor)!=actor:
                raise ValueError('Conflicting package actor records')
    if package:
        starts &= {package.casefold()}
    level = formation.one(starts,'unambiguous conversation start package')
    candidates = sorted((a for (pkg,_),a in actors.items() if pkg==level),
                        key=lambda a:(a['distanceCm'],a['name']))
    return dict(package=level,candidates=candidates[:24],omitted=max(0,len(candidates)-24))


def forecast(exe, cinema, foot, graph, region=None, scan=None, package=None):
    # This function cannot access world samples or AI messages.
    spans = windows(cinema)
    if not spans or (len(spans)==1 and spans[0][-1]['ms']<FROZEN['placementMs']):
        raise ValueError('No evidence of placement or an early entry transition')
    first = spans[0]
    time = min(FROZEN['placementMs'],first[-1]['ms'])
    sample = max(f['ms'] for f in first if f['ms']<=time)
    data,tags,missing = formation.request(cinema,foot,graph,sample)
    data['startPlace'] = 'foot'  # Keep the walk-in boundary separate from the stationary pawn.
    if region:
        opening_rays = region.sight(data['start'],data['mark'])
        data['sightToMark'] = not all(opening_rays)
    context = {}
    if scan:
        represented = {a['tag'].casefold() for f in first for a in f['people']}
        represented.update(a['tag'].casefold() for a in foot['squad'])
        context = nearby(scan,cinema['game'],graph['name'],data['owner']['at'],represented,package)
        data['bystanders'] = context['candidates']
    plan = formation.predict(exe,data)
    if scan:
        if plan.get('bystanders')!=len(data['bystanders']):
            raise ValueError('Predictor did not accept bystanders. Rebuild mevr-scene-predict.')
        context.update(authored=plan['authored'],hold=plan['holdFormation'])
    cast = {'player':dict(at=plan['place'],squad=False)}
    walks = {}
    for spot in plan['spots']:
        tag = tags[spot['id']]
        if 'restore' in spot or spot.get('owner'):
            cast[tag] = dict(at=spot.get('from',spot['at']),squad=bool(spot.get('squad')))
            if spot['walk'] and 'restore' in spot:
                issued = time+1000*spot['delayS']
                walks[tag] = [dict(ms=issued,kind='walk goal',at=spot['at'])]
                if region:
                    start = cast[tag]['at']
                    goal = [*spot['at'][:2],start[2]]
                    hit = region.sweep(start,goal)
                    if hit and hit['cm'] < math.dist(start,goal)-FROZEN['stopCm']:
                        walks[tag].append(dict(ms=issued+1000*hit['cm']/FROZEN['speedCmS'],
                                               kind='obstructed',hit=hit))
    marks = changes(cinema,sample,cast)
    routes = {k:navigation.alternatives(cast[k]['at'],plan['place'],events,region) for k,events in walks.items()}
    if region and cinema['game']=='LE2':
        for tag,options in routes.items():
            options['ifRetry'] = navigation.precise_step(cast[tag]['at'],plan['place'],walks[tag][0]['at'],region)
    branches = (dict(geometry=scenario(exe,cast,marks,None,region,walks), environment=region.info,
                     openingRays=opening_rays, start=data['start']) if region else
                dict(clear=scenario(exe,cast,marks,False),blocked=scenario(exe,cast,marks,True)))
    return dict(sampleMs=sample, placementMs=time, opening=plan['opening'], mark=data['mark'],
                cast=cast, unbound=missing, walks=walks, marks=marks, nearby=context, navigation=routes,
                **branches,
                pathModel='straight', speedCmS=FROZEN['speedCmS'],stopCm=FROZEN['stopCm'])


def commands(recording, bindings, marks):
    result = {}
    unmatched = set()
    seen = {}
    for event in recording['observation']['interventions']:
        stage = re.match(r"stage once: (.+?) at [\d.]+ s: put on its mark ", event['detail'])
        move = event['kind']=="the scene's place for Shepard rests" and 'the player goes there under a dip' in event['detail']
        if stage or move:
            tag = 'player' if move else bindings.get(stage[1])
            hi = event['beforeMs']
            if hi is None:
                continue
            candidates = [m for m in marks if m['actor']==tag and m['ms']<=hi]
            if not candidates:
                unmatched.add(event['detail'])
                continue
            result.setdefault(tag,[]).append(dict(event,kind='place',at=candidates[-1]['at'],
                                                  ms=((event['afterMs'] or 0)+hi)/2))
            continue
        if event['kind'] not in ('walk goal','retry','refused','stalled','arrived'):
            continue
        actor = event['actor']
        key = actor.split()[0]
        if key not in bindings:
            unmatched.add(actor)
            continue
        tag = bindings[key]
        if seen.setdefault(tag, actor)!=actor:
            raise ValueError('Ambiguous pawn binding')
        lo,hi = event['afterMs'],event['beforeMs']
        if hi is None:
            continue  # No following sample to score.
        result.setdefault(tag,[]).append(dict(event,ms=((lo or 0)+hi)/2))
    return result, sorted(unmatched)


def compare(plan,cinema,world,bindings):
    if (cinema['game'],cinema['scenes'],world['observation']['mode']) != (world['game'],world['scenes'],'world'):
        raise ValueError('Mismatched recordings')
    if [w[0]['entry'] for w in windows(cinema)] != [w[0]['entry'] for w in windows(world)]:
        raise ValueError('Different entry sequence')
    logged,unknown = commands(world,bindings,plan['marks'])
    if set(logged)-set(plan['cast']):
        raise ValueError('Unbound actor in replay')
    scores = {}
    frames = [(f['ms'],formation.unique(f['people'])) for f in world['observation']['frames']
              if f['held'] and f['ms']>=plan['placementMs']]
    if not frames:
        raise ValueError('No held samples')
    for tag,actor in plan['cast'].items():
        visible = [(ms,c[tag]['at']) for ms,c in frames if tag in c and not c[tag]['hidden']]
        row = scores[tag] = dict(samples=len(visible))
        for branch in (('geometry',) if 'geometry' in plan else ('clear','blocked')):
            moves = [dict(m,kind='place') for m in plan[branch] if m['actor']==tag and
                     m['decision'] in ('a real move','cut')]
            # A staging move cancels any pending opening request.
            walks = [e for e in plan['walks'].get(tag,[]) if not moves or e['ms']<moves[0]['ms']]
            row.setdefault('forecast',{})[branch] = measure(actor['at'],walks+moves,visible)
            if tag in plan.get('navigation',{}):
                until = min((m['ms'] for m in plan[branch] if m['actor'] in ('player',tag) and
                             m['decision'] in ('cut','a real move')), default=math.inf)
                row['forecast'][branch]['alternatives'] = navigation.evaluate(plan['navigation'][tag],visible,until)
                step = plan['navigation'][tag].get('ifRetry')
                if step and not unknown:
                    score = navigation.retry_score(step,logged.get(tag,[]),visible,until)
                    if score:
                        row['conditionalRetry'] = score
        if not unknown:
            row['commandReplay'] = measure(actor['at'],logged.get(tag,[]),visible)
            full = [(f['ms'],a['at']) for f in world['observation']['frames'] if f['held']
                    for a in f['people'] if not a['hidden'] and a['tag'].casefold()==tag]
            row['progress'] = navigation.progress(logged.get(tag,[]),full)
    return dict(game=world['game'],scene=world['scenes'],cinema=cinema['observation']['digest'],
                world=world['observation']['digest'],assumptions=FROZEN,plan=plan,bindings=bindings,
                unmapped=unknown,actors=scores)


def measure(start, events, visible):
    points,trace = run(start,events,[t for t,_ in visible])
    errors = [math.dist(p[:2],at[:2]) for p,(_,at) in zip(points,visible,strict=True)]
    return dict(error=describe(errors),events=trace,
                series=[[t,round(e,2)] for (t,_),e in zip(visible,errors,strict=True)])


def review(results, baselines=()):
    """Render comparison plots with separate legends for predictions and replay."""
    prior = {r['world']:r for r in baselines}
    if baselines and (len(prior)!=len(baselines) or set(prior)!={r['world'] for r in results}):
        raise ValueError('Need one baseline per recording')
    page = ['''<!doctype html><meta charset="utf-8"><title>Director movement validation</title>
<style>
body{background:#101b26;color:#dfeaf6;font:16px/1.55 system-ui;max-width:940px;margin:3em auto;padding:0 2em}
h2{border-top:1px solid #52718e;padding-top:1em;margin-top:2em}h3{margin-bottom:.25em}p{color:#b8ccda}
svg{width:100%;max-height:140px;background:#172637}summary{cursor:pointer}b{color:#f9bd79}
</style><h1>Director movement validation</h1>
<p>Horizontal error over time in cm. Each actor has its own scale. Values below are peak / last.
Geometry uses static collision, scripted trigger volumes and straight walks. Clear and Blocked are
alternative assumptions for later routes when no geometry is supplied. Replay uses recorded requests,
outcomes and placement events and cannot count as a prediction. Times use each recording's own start.</p>''']
    if prior:
        page.append('<p>Baseline is the previous geometry forecast when available, otherwise the clear route, on identical recording windows. '
                    'Overlapping lines indicate equal errors.</p>')
    for result in results:
        plan = result['plan']
        old = prior.get(result['world'])
        if old and (old['cinema']!=result['cinema'] or old['assumptions']!=result['assumptions'] or
                    old['actors'].keys()!=result['actors'].keys()):
            raise ValueError('Incompatible baseline')
        name = result['scene'][0]['conversation'].split('.')[0].removeprefix('BioConversation ')
        page.append(f'<h2>{escape(result["game"])} · {escape(name)} · {escape(result["world"][:8])}</h2>'
                    f'<p>{escape(plan["opening"])} · start {escape(str(plan.get("start",plan["cast"]["player"]["at"])))} · '
                    f'placement {plan["placementMs"]} ms · {len(plan["marks"])} changes of mark</p>')
        if plan.get('nearby'):
            ctx = plan['nearby']
            state = 'hold formation' if ctx['hold'] else 'normal formation rules'
            page.append(f'<p>Package estimate · {len(ctx["candidates"])} nearby candidates · '
                        f'{escape(ctx["authored"] or "no arrangement detected")} · {state}</p>')
        if 'geometry' in plan:
            counts = plan['environment']['counts']
            rays = ['clear' if h is None else f'{h["cm"]} cm' for h in plan['openingRays']]
            page.append(f'<p>Opening rays · {" / ".join(rays)}<br>{counts["triangles"]:,} triangles · '
                        f'{counts["triggers"]} volumes · {counts["missing"]} unresolved references · '
                        f'{counts.get("noReference",0)} components without explicit mesh · '
                        f'{counts["noHull"]} missing hulls across selected packages</p>')
            for mark in plan['geometry']:
                reasons = [edge['name'] for edge in mark.get('crossings',[]) if edge['touch']]
                if mark['hit']:
                    reasons.append(mark['hit']['name'])
                page.append(f'<div>{mark["ms"]/1000:.2f}s · {escape(mark["actor"])} · '
                            f'{escape(mark["decision"])} · {escape(", ".join(reasons) or "no static blocker")}</div>')
        if result['unmapped'] or plan['unbound']:
            page.append('<b>Missing bindings · '+escape(str(result['unmapped']+plan['unbound']))+'</b>')
        for tag,row in result['actors'].items():
            if old and old['actors'][tag]['samples']!=row['samples']:
                raise ValueError('Different baseline sample counts')
            page.append(f'<h3>{escape(tag)} · {row["samples"]} samples</h3>')
            if not row['samples']:
                continue
            traces = [(k.title(),color,row['forecast'][k]) for k,color in
                      [('clear','#69dcd2'),('blocked','#efbb6a'),('geometry','#69dcd2')] if k in row['forecast']]
            if 'commandReplay' in row:
                traces.append(('Replay','#c8a5ff',row['commandReplay']))
            if old:
                earlier = old['actors'][tag]['forecast']
                base = earlier['geometry'] if 'geometry' in earlier else earlier['clear']
                if [t for t,_ in base['series']]!=[t for t,_ in traces[0][2]['series']]:
                    raise ValueError('Different baseline sample times')
                traces.insert(0,('Baseline','#efbb6a',base))
            peak = max(r['error']['peakCm'] for _,_,r in traces)
            labels,lines = [],[]
            for label,color,r in traces:
                err = r['error']
                labels.append(f'<span style="color:{color}">{label} {err["peakCm"]} / {err["lastCm"]}</span>')
                series = r['series']
                first,last = series[0][0],series[-1][0]
                if peak:
                    points = ' '.join(f'{900*(t-first)/max(1,last-first):.1f},{125-120*e/peak:.1f}' for t,e in series)
                    dash = 'stroke-dasharray="5 5"' if label=='Replay' else ''
                    lines.append(f'<polyline points="{points}" fill="none" stroke="{color}" stroke-width="2.5" {dash}/>')
            page.append(' &nbsp; '.join(labels))
            if peak:
                page.append('<svg viewBox="0 0 900 130">'+''.join(lines)+'</svg>'
                            f'<small>{first/1000:g} to {last/1000:g} s · scale 0 to {peak} cm</small>')
            if tag in plan.get('navigation',{}):
                nav = plan['navigation'][tag]
                page.append('<p>Player clearance · '+escape(nav['contact'])+' · '+escape(nav.get('detour','no detour tested'))+'</p>')
                for branch,r in row['forecast'].items():
                    for key,errors in r.get('alternatives',{}).items():
                        if errors:
                            page.append(f'<div>First walk · {escape(branch)} · {escape(key)} · '
                                        f'{errors["peakCm"]} / {errors["lastCm"]} cm</div>')
                score = row.get('conditionalRetry')
                if score and score['error']:
                    step = nav['ifRetry']
                    err = score['error']
                    page.append(f'<div>Given retry at {score["retryMs"]/1000:.2f} s · {escape(step["reason"])} · '
                                f'expected {escape(step["outcome"])} at {score["expectedMs"]/1000:.2f} s · '
                                f'{err["peakCm"]} / {err["lastCm"]} cm through first attempt</div>')
            for attempt in row.get('progress',[]):
                if attempt.get('samples'):
                    page.append(f'<div>Recorded {escape(attempt["outcome"])} · {attempt["quietMs"]/1000:.2f} s '
                                f'since last 8 cm of progress · {attempt["leftCm"]} cm from goal</div>')
            for label,_,r in traces:
                if r['events']:
                    page.append('<div>'+label+' · '+' → '.join(f'{e["ms"]/1000:.2f}s {escape(e["kind"])}'
                                                                 for e in r['events'])+'</div>')
    return '\n'.join(page)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    if sys.argv[1:2] == ['review']:
        parser.add_argument('reports',nargs='+',type=Path)
        parser.add_argument('--baseline',nargs='+',type=Path,default=[])
        parser.add_argument('--html',required=True,type=Path)
        args = parser.parse_args(sys.argv[2:])
        reports = [json.loads(path.read_bytes()) for path in args.reports]
        if len({r['world'] for r in reports})!=len(reports):
            parser.error('Repeated world recording')
        html = review(reports,[json.loads(path.read_bytes()) for path in args.baseline])
        with args.html.open('x',encoding='utf8') as out:
            out.write(html)
        return
    for key in ('cinema','world-log','poses','out'):
        parser.add_argument('--'+key,type=Path,required=True)
    parser.add_argument('--exe',type=Path,default=Path('build-trilogy/Release/mevr-scene-predict.exe'))
    parser.add_argument('--bind',nargs=2,action='append',default=[],metavar=('CLASS_OR_NAME','TAG'))
    parser.add_argument('--geometry',type=Path,help='private collision region for this take')
    parser.add_argument('--nearby-scan',type=Path,help='estimate bystanders from a private plain conversation scan')
    parser.add_argument('--start-package',help='select one package when several start this conversation')
    args = parser.parse_args()
    if args.start_package and not args.nearby_scan:
        parser.error('--start-package requires --nearby-scan')
    if len(dict(args.bind))!=len(args.bind):
        parser.error('Repeated class binding')
    cinema = json.loads(args.cinema.read_bytes())
    world = extract(args.world_log.read_text(encoding='utf-8-sig'))
    name = cinema['scenes'][0]['conversation'].removeprefix('BioConversation ').casefold()
    graph = formation.one((g for g in formation.scene_director.records(args.poses,['conversation'])
                           if g['name'].casefold()==name and g['game']==cinema['game']), 'conversation')
    region = None
    if args.geometry:
        from scene_geometry import Region
        region = Region(args.geometry,cinema['game'])
    plan = forecast(args.exe,cinema,world['observation']['foot'],graph,region,args.nearby_scan,args.start_package)
    result = compare(plan,cinema,world,dict(args.bind))
    with args.out.open('x',encoding='utf8') as out:
        json.dump(result,out,allow_nan=False,indent=2)
    print(plan['opening'],plan['placementMs'],'ms,',len(plan['marks']),'mark changes, unmapped',result['unmapped'])


if __name__ == '__main__':
    main()
