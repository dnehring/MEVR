# SPDX-License-Identifier: MIT
"""First-walk alternatives. Keep simulated paths separate from observed progress."""
import math

from scene_formation import along, around_player, path
from scene_transfer import FROZEN, describe

# AiWalk.hpp / AiWalk.cpp. A reported stall can follow actual motion loss by two seconds.
PROGRESS_CM = 8
STALL_MS = 2000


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
