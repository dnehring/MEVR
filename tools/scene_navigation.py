# SPDX-License-Identifier: MIT
"""First-walk alternatives. Keep simulated paths separate from observed progress."""
import math

from scene_formation import along, around_player, path
from scene_transfer import FROZEN, describe

# AiWalk.hpp / AiWalk.cpp. A reported stall can follow actual motion loss by two seconds.
PROGRESS_CM = 8
STALL_MS = 2000
PRECISE_SPEED = 30  # cm/s, independent EXIT2 measurement in research/conversation-exits.md
ARRIVE_CM = 25  # AiWalk.hpp, precise step


def precise_step(start, pin, goal, region):
    """LE2 fallback hypothesis relative to a possible retry. Freeze the opening pose."""
    dx,dy = goal[0]-start[0],goal[1]-start[1]
    length = math.hypot(dx,dy)
    travel = max(0,length-ARRIVE_CM)
    reason = 'arrival tolerance'
    if travel:
        dx,dy = dx/length,dy/length
        hit = region.sweep(start,[*goal[:2],start[2]])
        if hit and hit['cm']<travel:
            travel,reason = hit['cm'],'static obstruction'
        x,y = pin[0]-start[0],pin[1]-start[1]
        forward,side = x*dx+y*dy,abs(x*dy-y*dx)
        radius = FROZEN['clearanceCm']
        if abs(start[2]-pin[2])<=180 and side<radius and forward>0:
            contact = forward-math.sqrt(radius**2-side**2)
            if contact<0:
                return dict(reason='already inside clearance')
            if contact<travel:
                travel,reason = contact,'player clearance'
    route = [[0,*start]]
    if travel:
        route.append([travel/PRECISE_SPEED,start[0]+travel*dx,start[1]+travel*dy,start[2]])
    arrived = reason=='arrival tolerance'
    progress = travel if arrived else math.floor(travel/PROGRESS_CM)*PROGRESS_CM
    return dict(route=route,reason=reason,speedCmS=PRECISE_SPEED,
                outcome='arrived' if arrived else 'stalled',
                terminalAfterMs=round(1000*progress/PRECISE_SPEED)+(0 if arrived else STALL_MS))


def retry_score(step, events, samples, until):
    """Use only the first switch as a clock. Later events censor scoring and verify timing."""
    if 'route' not in step or [e['kind'] for e in events[:2]]!=['walk goal','retry']:
        return None
    origin = events[1]['ms']
    if origin>=until:
        return None
    end = events[2] if len(events)>2 and events[2]['ms']<until else None
    cutoff = end['ms'] if end else until
    errors = [(ms-origin,math.dist(along(step['route'],(ms-origin)/1000)[:2],p[:2]))
              for ms,p in samples if origin<=ms<cutoff]
    result = dict(retryMs=origin,expectedMs=origin+step['terminalAfterMs'],samples=len(errors),
                  error=describe([e for _,e in errors]),firstSecond=describe([e for t,e in errors if t<=1000]))
    if end and end['kind'] in ('arrived','stalled'):
        result.update(observed=end['kind'],timingErrorMs=result['expectedMs']-end['ms'])
    return result


def alternatives(start, pin, walks, region=None):
    """Two hypotheses for a stationary player. Never use sampled actor positions here."""
    speed,stop,radius = (FROZEN[k] for k in ('speedCmS','stopCm','clearanceCm'))
    issued = walks[0]['ms']
    goal = walks[0]['at']
    keys = path({'from':start,'at':goal,'walk':True,'delayS':0},speed,stop)
    result = dict(issuedMs=issued, routes={})
    if len(keys)==1 or abs(start[2]-pin[2])>180:
        return dict(result,contact='no planar crossing')
    dx,dy = goal[0]-start[0],goal[1]-start[1]
    length = math.hypot(dx,dy)
    x,y = pin[0]-start[0],pin[1]-start[1]
    forward = (x*dx+y*dy)/length
    side = abs(x*dy-y*dx)/length
    limit = length-stop
    if len(walks)>1:
        limit = min(limit,walks[1]['hit']['cm'])
    closest = math.hypot(side,forward-min(limit,max(0,forward)))
    result['minStraightCm'] = round(closest,2)
    if closest>=radius:
        return dict(result,contact='static obstruction first' if len(walks)>1 else 'clear')
    if math.hypot(x,y)<radius:
        result['contact'] = 'already inside clearance'
    else:
        result['contact'] = 'approaches player'
        travel = max(0,forward-math.sqrt(max(0,radius**2-side**2)))
        seconds = travel/speed
        result['routes']['stop'] = [[0,*start],[seconds,*along(keys,seconds)]]
        result['ifStoppedMs'] = round(issued+seconds*1000+STALL_MS)
    curve = around_player(keys,pin,speed,radius)
    if not curve:
        return dict(result,detour='endpoint inside clearance')
    if region:
        for a,b in zip(curve,curve[1:]):
            if a[0]==b[0]:
                continue
            hit = region.sweep(a[1:],b[1:])
            if hit:
                return dict(result,detour='static obstruction',hit=hit)
    result['routes']['pass'] = curve
    return dict(result,detour='static sweep clear' if region else 'untested')


def evaluate(options, visible, end_ms):
    """Compare both hypotheses until the first placement changes the walking problem."""
    origin = options['issuedMs']
    samples = [((t-origin)/1000,p) for t,p in visible if origin<=t<end_ms]
    return {key:describe([math.dist(along(route,t)[:2],at[:2]) for t,at in samples])
            for key,route in options['routes'].items()}


def progress(events, samples):
    """Diagnostic only. Measure progress between logged attempts and terminal events."""
    attempts = []
    active = None
    for event in events:
        kind = event['kind']
        if kind=='walk goal':
            active = dict(startMs=event['ms'],attemptMs=event['ms'],goal=event['at'])
        elif active and kind=='retry':
            active['attemptMs'] = event['ms']
        elif active and kind in ('stalled','arrived','refused','place'):
            points = [(t,p) for t,p in samples if active['attemptMs']<=t<=event['ms']]
            active.update(outcome=kind,endMs=event['ms'],samples=len(points))
            if points:
                last,anchor = points[0]
                for t,p in points[1:]:
                    if math.dist(anchor[:2],p[:2])>=PROGRESS_CM:
                        last,anchor = t,p
                active.update(lastProgressMs=last,quietMs=event['ms']-last,
                              leftCm=round(math.dist(points[-1][1][:2],active['goal'][:2]),2))
            attempts.append(active)
            active = None
    return attempts
