# SPDX-License-Identifier: MIT
"""Any scene on demand (docs/scene-confidence-plan.md step 1, lane REACH1, 2026-11-28; research/99-scene-reach.md): for each scene
the scene ledger lists (tools/scene-ledger.py), a "route" a runner can drive the way a player reaches it, from the game files and
the saves this machine has. Identifiers and places only; everything this writes is game data, kept in the scene tools' durable
home (tools/scene_data.py: %LOCALAPPDATA%\\MEVR\\scene-data\\<game>\\reach; `scene_data.py rebuild` makes the routes again).

    python -I tools/scene-reach.py routes --game LE2|LE3 --scans <folder or .jsonl ...> [--doors <dump>] [--out <folder>]
                                          [--scanner <conversation-scan.exe>] [--no-nav]
    python -I tools/scene-reach.py route  --game LE2|LE3 --scene <key or conversation name> [as routes]   one route, as JSON
    python -I tools/scene-reach.py preflight --game LE2|LE3 --scene <key ...> [--assume-bool <id=0|1 ...>]   scans only, no save access
    python -I tools/scene-reach.py branches --game LE2|LE3 --corpus <json> --out <new folder> [--scene <key> --walk <opening> <log>]
    python -I tools/scene-reach.py sample --game LE2|LE3 [--out <folder>] [--per 2]    a sample of every kind and hold, reachable first
    python -I tools/scene-reach.py tally  --game LE2|LE3 [--out <folder>]             the runs' results (results.jsonl) per kind
    python -I tools/scene-reach.py modes  --game LE2|LE3 [--write]    started runs judged again from their stretch's log: a scene
                                                                      sent to the 3D screen after its begin line is not first person
    python -I tools/scene-reach.py mode   --file <walk.txt> [--conversation <name>]   one run's final mode (conversation-walk.ps1)

A route (one JSON object, `routes.jsonl` one per scene shown in the world):
  id, key, name, kind, hold, startFlags     the ledger's row (tools/sequel-scene-census.py's kinds, holds and start flags)
  package, map, openMap                     the start's package, its map token and the persistent level (`open <openMap>`)
  arrival                                   how the runner reaches the level: an entry of tools/scene-reach-arrivals.json (a save of
                                            the machine's, loaded only; a fixture into the run's own slot 990-999; console lines
                                            after the load, a ride's `mevr convo pick n`; `open <map>`, the game's own load)
  reach                                     how far the arrival is known to bring the scene: `visible` (the save records the
                                            start's package visible), `loaded`, `seen` (a run's `mevr stream chunks` after that
                                            arrival showed it visible), `map` (the same map, the package not streamed by it),
                                            `open` (only the map's own load), `none`
  method                                    how a player starts it: `use` (A at the event's originator: a point of interest, a
                                            pawn, a door: SeqEvent_Used, BioSeqEvt_OnPlayerActivate, SFXSeqEvt_SFXDoorInteraction),
                                            `touch` (walk into the trigger: SeqEvent_Touch, SFXSeqEvt_Touch), `fire` (no use or
                                            touch: the level's script fired from the event's first action, the way its own event
                                            would, then the start itself)
  use                                       the thing used or touched (place), `stand` where the player stands to use it and
                                            `face` the yaw (degrees) and `pitch` he looks at it with
  approach                                  `from` (a door marker, a node, or a line when the level has no navigation there),
                                            `path` the nav graph's waypoints from there to `stand` (research/81 section 9's
                                            `--nav-graph --with-nodes`: the floor's specs), `lengthM`
  fires                                     the fallbacks: [{class, text, input}] for `mevr instances <class> <text>` and `mevr
                                            activate 0 <input>`: the event's first action, then the start action
  owner                                     the conversation owner's place (the census's), `markM` and `opening` the ledger's
                                            prediction

The runner is tools/scene-reach.ps1 (it calls this for the route, then tools/le2-halcyon-run/conversation-walk.ps1).
Tests: tests/SceneReachTests.py (ctest mevr-scene-reach).
"""
import collections
import glob
import heapq
import importlib.util
import json
import math
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))
GAMES = ('LE2', 'LE3')
USE_EVENTS = {'SeqEvent_Used', 'BioSeqEvt_OnPlayerActivate', 'SFXSeqEvt_SFXDoorInteraction'}
TOUCH_EVENTS = {'SeqEvent_Touch', 'SFXSeqEvt_Touch'}
STAND_USE = 120.0       # the player stands this far from a point of interest or a door he uses
STAND_TALK = 150.0      # ... or from a pawn he talks to (the interact line's reach is larger; the game's talk range)
ABSENT_M = 15.0         # the presence rules' worldAbsentM: Shepard farther than this from the owner (and out of its sight) at the
                        # opening, and the scene plays on the 3D screen (research/110 section 11.2: ME3's Batarian hacker, 59 m)
APPROACH = (600.0, 1000.0, 2000.0)   # the walk up: at least, ideally, at most (units along the floor)
NEAR_NODE = 400.0       # a floor node this near the stand point (flat) starts the walk's last leg
NODE_RISE = 150.0
WALK_MAX = 4000.0       # after the arrival: walk from where the player stands when the floor's way is no longer (40 m)
LINE_WALK_MAX = 6000.0  # ... or, with no navigation there, a straight walk on the same floor this long (the Normandy's deck)
GAME_DIR = r'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition\Game'
# Never reached by this tool (the standing rule: romance levels are never streamed plainly): a romance or relationship scene or level.
ROMANCE = re.compile(r'rom(ance)?_|_rom\d|romance|relationship|love|_lov_|sex|(?-i:(^|_|\d)Rom([A-Z_]|$))', re.IGNORECASE)


def _load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


SD = _load('mevr_scene_data', 'scene_data.py')   # where the scans, the ledger and the routes live


def flat(a, b):
    return math.hypot(a[0] - b[0], a[1] - b[1])


def yaw_to(a, b):
    return math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))


def toward(a, b, units):
    d = flat(a, b)
    if d < 1.0:
        return [a[0], a[1], a[2]]
    return [a[0] + (b[0] - a[0]) / d * units, a[1] + (b[1] - a[1]) / d * units, a[2]]


def ahead(at, yaw_deg, units):
    r = math.radians(yaw_deg or 0.0)
    return [at[0] + math.cos(r) * units, at[1] + math.sin(r) * units, at[2]]


def map_token(package):
    parts = (package or '').split('_')
    return parts[1].lower() if len(parts) > 1 else (package or '').lower()


def save_root(game):
    docs = os.path.join(os.environ.get('USERPROFILE', ''), 'Documents')
    return os.path.join(docs, 'BioWare', 'Mass Effect Legendary Edition', 'Save', 'ME' + game[-1])


def game_dir(game):
    return os.path.join(os.environ.get('MEVR_GAME_DIR', GAME_DIR), 'ME' + game[-1], 'BioGame')


def expand(path):
    return os.path.expandvars(path.replace('%LOCALAPPDATA%', os.environ.get('LOCALAPPDATA', '')))


# ---- Where the machine can start: its saves, fixtures, rides and the game's own loads ------------------------------------------

def read_save(game, path, cache):
    """{map, location, visible, loaded} of a save (tools/le2-save.py / le3-save.py `info --json`, read only), cached by size+time."""
    st = os.stat(path)
    stamp = f'{st.st_size}:{int(st.st_mtime)}'
    hit = cache.get(path)
    if hit and hit.get('stamp') == stamp:
        return hit
    tool = os.path.join(HERE, 'le2-save.py' if game == 'LE2' else 'le3-save.py')
    out = subprocess.run([sys.executable, '-I', tool, 'info', '--json', path], capture_output=True, text=True)
    if out.returncode != 0:
        return None
    d = json.loads(out.stdout).get('data') or {}
    loc = d.get('location') or {}
    levels = d.get('levels') or []
    info = {'stamp': stamp, 'map': map_token(d.get('base_level_name')), 'level': d.get('base_level_name'),
            'location': [loc.get('x', 0.0), loc.get('y', 0.0), loc.get('z', 0.0)],
            'visible': sorted(l['name'].lower() for l in levels if l.get('should_be_visible')),
            'loaded': sorted(l['name'].lower() for l in levels if l.get('should_be_loaded'))}
    cache[path] = info
    return info


def arrivals(game, out_dir, config=None):
    """Every way in (tools/scene-reach-arrivals.json, plus every save of the machine's careers), with what each streams."""
    config = config or json.load(open(os.path.join(HERE, 'scene-reach-arrivals.json'), encoding='utf-8'))
    cache_file = os.path.join(out_dir, 'saves-cache.json')
    cache = json.load(open(cache_file, encoding='utf-8')) if os.path.exists(cache_file) else {}
    seen_file = os.path.join(out_dir, 'arrivals-seen.json')
    seen = json.load(open(seen_file, encoding='utf-8-sig')) if os.path.exists(seen_file) else {}   # PowerShell writes it
    root = save_root(game)
    found = []
    listed = set()
    lazarus = None
    for a in config.get(game, []):
        a = dict(a)
        info = None
        if a.get('save'):
            # A save that arrives at a wheel requires the configured reply. Its saved
            # visible levels cannot establish a second, on-foot arrival.
            if not (a.get('route') or a.get('open')) or '-ArriveAtWheel' in a.get('loadArgs', []):
                listed.add(a['save'].lower())
            path = os.path.join(root, a['save'])
            info = read_save(game, path, cache) if os.path.exists(path) else None
        elif a.get('fixture'):
            f = a['fixture']
            src = expand(f['from'])
            if not os.path.exists(src):
                continue
            info = dict(read_save(game, src, cache) or {})
            if f.get('state') is not None and game == 'LE2':
                lazarus = lazarus or _load('lazarus_fixture', os.path.join('le2-halcyon-run', 'lazarus-fixture.py'))
                room = lazarus.ROOMS.get(f['state'] if isinstance(f['state'], int) else str(f['state']))
                if room:
                    info['location'] = list(room[1])
                    info['visible'] = sorted({v.lower() for v in room[2]})
                    info['loaded'] = sorted({v.lower() for v in room[2] + room[3]})
        if info is None:
            continue
        if a.get('route') or a.get('open'):
            # A ride or a load: what it streams is the game's, learned by a run (`mevr stream chunks`, arrivals-seen.json).
            learned = seen.get(f"{game}:{a['id']}")
            info = dict(info)
            info['visible'] = sorted(learned['visible']) if learned else []
            info['loaded'] = sorted(learned.get('loaded', learned['visible'])) if learned else []
            if learned and learned.get('map'):
                info['map'] = learned['map']
            if learned and learned.get('location'):
                info['location'] = learned['location']
            info['learned'] = bool(learned)
        a.update({k: info[k] for k in ('map', 'location', 'visible', 'loaded') if k in info})
        a['learned'] = info.get('learned', True)
        found.append(a)
        if a.get('open'):
            # Each map a run opened from this save: an arrival of its own once seen (`open <map>` after the load).
            for sid, learned in sorted(seen.items()):
                prefix = f"{game}:{a['id']}:"
                if sid.startswith(prefix):
                    open_map = sid[len(prefix):]
                    found.append({'id': f"{a['id']}:{open_map}", 'save': a['save'], 'route': [f'open {open_map}'],
                                  'map': learned.get('map') or map_token(open_map), 'location': learned.get('location') or [0.0, 0.0, 0.0],
                                  'visible': sorted(learned['visible']), 'loaded': sorted(learned.get('loaded', learned['visible'])),
                                  'learned': True})
    # Every other save of the machine's careers (loaded only, never written; the runner's slots 990-999 left out).
    for path in sorted(glob.glob(os.path.join(root, '*', '*.pcsav'))):
        rel = os.path.relpath(path, root)
        if rel.lower() in listed or re.search(r'Save_099\d', rel):
            continue
        info = read_save(game, path, cache)
        if info:
            a = {'id': 'save:' + rel.replace('\\', '/'), 'save': rel, **{k: info[k] for k in ('map', 'location', 'visible', 'loaded')},
                 'learned': True}
            # A run's `mevr stream chunks` after loading it beats the save's own record (ME3's Save_0090 records the Presidium
            # visible; loaded, the docks' wheel draws it not at all: lane REACH1's run).
            learned = seen.get(f"{game}:{a['id']}")
            if learned:
                a.update({'visible': sorted(learned['visible']), 'loaded': sorted(learned.get('loaded', learned['visible'])), 'measured': True})
            found.append(a)
    os.makedirs(out_dir, exist_ok=True)
    json.dump(cache, open(cache_file, 'w', encoding='utf-8'), indent=0)
    return found


def persistent_levels(game):
    """{map token: BioP_ name} from the game's cooked folders (the `open` command's name)."""
    names = {}
    base = game_dir(game)
    for folder in [os.path.join(base, 'CookedPCConsole')] + glob.glob(os.path.join(base, 'DLC', '*', 'CookedPCConsole')):
        for f in glob.glob(os.path.join(folder, 'BioP_*.pcc')):
            n = os.path.splitext(os.path.basename(f))[0]
            # ME3's multiplayer maps are no arrival: `open BioP_MPTowr` from a career sat on a loading screen 10 minutes until the
            # watchdog ended the run (the night of 2026-12-05), and every load after it failed.
            if n.lower().startswith('biop_mp'):
                continue
            names.setdefault(map_token(n), n)
    return names


def choose_arrival(package, at, found, open_map, opens):
    """The arrival that brings the start's package nearest: visible, loaded, a run saw it, the same map, the map's own load."""
    pkg = package.lower()
    token = map_token(package)
    best = None
    for a in found:
        if a.get('open'):
            continue
        if pkg in a.get('visible', []):
            # Measured by a run (a ride's or a save's chunks after the load) before a save's own record.
            measured = bool(a.get('route') or a.get('measured'))
            rank = 5 if measured else 4
            reach = 'seen' if measured else 'visible'
        elif pkg in a.get('loaded', []):
            rank, reach = 3, 'loaded'
        elif a.get('measured') and a.get('map') == token:
            rank, reach = 0, 'map'   # a run saw this save not draw it
        elif a.get('map') == token:
            rank, reach = 1, 'map'
        else:
            continue
        d = flat(a['location'], at) if at and a.get('location') else 1e9
        key = (rank, -d)
        if best is None or key > best[0]:
            best = (key, a, reach)
    if best and best[2] != 'map':
        return best[1], best[2]
    if open_map and opens:
        o = dict(opens[0])
        o['route'] = list(o.get('route') or []) + [f'open {open_map}']
        o['id'] = f"{o['id']}:{open_map}"
        return o, 'open'
    if best:
        return best[1], best[2]
    return None, 'none'


# ---- The way up: the nav graph ------------------------------------------------------------------------------------------------

def find_scanner(arg):
    for c in [SD.scanner(arg)] + sorted(glob.glob(os.path.join(ROOT, 'scratch', '*', '*', 'conversation-scan.exe'))) + \
            sorted(glob.glob(os.path.join(ROOT, '..', '..', '..', 'scratch', '*', '*', 'conversation-scan.exe'))):
        if c and os.path.exists(c):
            return os.path.abspath(c)
    return None


class Nav:
    """A level's floor (tools/conversation-scan --nav-graph <BioP> --with-nodes): nodes with places, the floor's specs as edges."""

    def __init__(self, records):
        records = list(records)
        self.nodes = {}
        self.edges = collections.defaultdict(list)
        for r in records:
            if r.get('kind') == 'node':
                self.nodes[f"{r['package']}:{r['path']}"] = r
        for r in records:
            if r.get('kind') != 'floor':
                continue
            a, b = r['from'], r['to']
            if a not in self.nodes or b not in self.nodes:
                continue
            w = math.dist(self.nodes[a]['at'], self.nodes[b]['at'])
            self.edges[a].append((b, w))
            if r.get('twoWay'):
                self.edges[b].append((a, w))
        self.reverse = collections.defaultdict(list)
        for a, outs in self.edges.items():
            for b, w in outs:
                self.reverse[b].append((a, w))

    @staticmethod
    def load(path):
        return Nav(json.loads(t) for t in open(path, encoding='utf-8') if t.startswith('{"kind":"node"') or t.startswith('{"kind":"floor"'))

    def nearest(self, at, within=NEAR_NODE, rise=NODE_RISE):
        best = None
        for k, n in self.nodes.items():
            if k not in self.edges and k not in self.reverse:
                continue
            d = flat(n['at'], at)
            if d <= within and abs(n['at'][2] - at[2]) <= rise and (best is None or d < best[0]):
                best = (d, k)
        return best[1] if best else None

    def to_goal(self, goal):
        """Floor distance from every node to the goal (walked toward it), and the next node on the way."""
        dist = {goal: 0.0}
        nxt = {goal: None}
        heap = [(0.0, goal)]
        while heap:
            d, k = heapq.heappop(heap)
            if d > dist.get(k, 1e18):
                continue
            for p, w in self.reverse[k]:
                nd = d + w
                if nd < dist.get(p, 1e18):
                    dist[p] = nd
                    nxt[p] = k
                    heapq.heappush(heap, (nd, p))
        return dist, nxt

    def approach(self, stand, prefer_packages=()):
        """(from, path, length) up to the stand point: a door marker 6-20 m up the floor first, else a node about 10 m up."""
        goal = self.nearest(stand)
        if goal is None:
            return None
        dist, nxt = self.to_goal(goal)
        lo, ideal, hi = APPROACH
        prefer = {p.lower() for p in prefer_packages}

        def score(k):
            n = self.nodes[k]
            d = dist[k]
            s = -abs(d - ideal) / 100.0
            if 'Door' in n['class']:
                s += 6.0
            if n.get('playerStart'):
                s += 3.0
            if prefer and n['package'].lower() in prefer:
                s += 2.0
            return s
        cands = [k for k, d in dist.items() if lo <= d <= hi]
        if not cands:
            cands = [max(dist, key=dist.get)] if len(dist) > 1 else []
        if not cands:
            return None
        start = max(cands, key=score)
        path = []
        k = start
        while k is not None:
            path.append(self.nodes[k]['at'])
            k = nxt[k]
        return {'from': start, 'fromClass': self.nodes[start]['class'], 'fromPackage': self.nodes[start]['package'],
                'path': thin(path) + [stand], 'lengthM': round(dist[start] / 100.0, 1)}

    def approach_live(self, stand, here, visible, walk_max=WALK_MAX):
        """After the arrival (the runner knows where the player stands and what is drawn): the floor's way from where he stands, when
        it is no longer than walk_max (no teleport at all); else from the drawn node nearest the stand point along the floor, at least
        6 m up it (a teleport there: where a player would come from), so the level's own streaming triggers are walked through."""
        goal = self.nearest(stand)
        if goal is None:
            return None
        dist, nxt = self.to_goal(goal)
        vis = {v.lower() for v in visible}

        def walk(start):
            path, k = [], start
            while k is not None:
                path.append(self.nodes[k]['at'])
                k = nxt[k]
            return thin(path) + [stand]
        me = self.nearest(here, within=300.0, rise=200.0) if here else None
        if me is not None and me in dist and dist[me] <= walk_max:
            return {'from': 'here', 'fromClass': self.nodes[me]['class'], 'fromPackage': self.nodes[me]['package'], 'teleport': False,
                    'path': [list(here)] + walk(me), 'lengthM': round((dist[me] + flat(here, self.nodes[me]['at'])) / 100.0, 1)}
        drawn = [k for k in dist if self.nodes[k]['package'].lower() in vis and dist[k] >= APPROACH[0]]
        if not drawn:
            return None
        lo, ideal, hi = APPROACH
        start = min(drawn, key=lambda k: (abs(dist[k] - ideal) if dist[k] <= hi else dist[k]) - (600.0 if 'Door' in self.nodes[k]['class'] else 0.0))
        return {'from': start, 'fromClass': self.nodes[start]['class'], 'fromPackage': self.nodes[start]['package'], 'teleport': True,
                'path': walk(start), 'lengthM': round(dist[start] / 100.0, 1)}


def thin(points, turn_deg=8.0, every=300.0):
    """The walk's waypoints: a node where the way turns at all, or every 3 m (a coarser walk cut a corner through a wall and a
    door's frame in the first run: the floor's nodes are the way, a straight line between far ones is not)."""
    if len(points) <= 2:
        return [list(p) for p in points]
    out = [list(points[0])]
    run = 0.0
    for i in range(1, len(points) - 1):
        a, b, c = out[-1], points[i], points[i + 1]
        run += flat(points[i - 1], b)
        turn = abs(((yaw_to(b, c) - yaw_to(a, b)) + 180.0) % 360.0 - 180.0)
        if turn > turn_deg or run >= every:
            out.append(list(b))
            run = 0.0
    out.append(list(points[-1]))
    return out


def nav_for(game, open_map, nav_dir, scanner, cache):
    if not open_map:
        return None
    if open_map in cache:
        return cache[open_map]
    path = os.path.join(nav_dir, f'{game.lower()}-{open_map.lower()}.jsonl')
    if not os.path.exists(path) and scanner:
        os.makedirs(nav_dir, exist_ok=True)
        subprocess.run([scanner, game_dir(game), path, '--nav-graph', open_map, '--game', game, '--with-nodes', '--threads', '6'],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    cache[open_map] = Nav.load(path) if os.path.exists(path) else None
    return cache[open_map]


# ---- A scene's route ------------------------------------------------------------------------------------------------------------

def owner_activation(s):
    via = s.get('via') or {}
    owner = (s.get('owner') or '').split('.')[-1]
    return (bool(owner) and via.get('eventClass') in USE_EVENTS and via.get('originator') == owner
            and bool(s.get('ownerAt')) and via.get('originatorAt') == s['ownerAt'])


def by_owner(engage):
    return bool(engage and engage.get('engageKnown') is not False and engage.get('start')
                and engage.get('engageHow') == 'by A')


def same_binding(start, engage):
    owner = engage.get('owner') or {}
    return (engage.get('package') == start['package'] and owner.get('level') == start.get('ownerAt')
            and bool(owner.get('tag')) and owner['tag'].lower() == (start.get('ownerTag') or '').lower())


def reach_start(starts, engage=None):
    """The start a player reaches best: a use or a touch with its place, else one with a script before it, else any."""
    def rank(s):
        via = s.get('via') or {}
        ev = via.get('eventClass') or ''
        return (ev in USE_EVENTS and bool(via.get('originatorAt')), ev in TOUCH_EVENTS and bool(via.get('originatorAt')),
                bool(via.get('firstOp')), bool(s.get('stageAt') or s.get('ownerAt')), not (s.get('packageFile') or '').count('\\DLC\\'))
    selected = max(starts, key=rank) if starts else None
    if not selected or not by_owner(engage) or owner_activation(selected):
        return selected
    # The ledger aims A at the owner. A different use (e.g. a door) can lead
    # to the same conversation via a different gate. Keep the fallback on
    # the owner's branch only when the binding is unambiguous.
    keys = ('package', 'packageSha256', 'owner', 'ownerAt', 'ownerTag')
    matches = [s for s in starts if owner_activation(s) and same_binding(s, engage)
               and all(s.get(k) == selected.get(k) for k in keys)]
    return matches[0] if len(matches) == 1 else selected


def prerequisites(start, assumptions=None):
    """One upstream path observed by the scanner. Branch outputs are evidence, never plot writes."""
    via = start.get('via') or {}
    chain = via.get('chain') or []
    complete = bool(chain) and chain[-1].get('op') == start['path']
    result = dict(package=start['package'], start=start['path'], event=via.get('eventClass'),
                  eventName=via.get('eventName'), owner=start.get('owner'), ownerTag=start.get('ownerTag'),
                  originator=via.get('originator'), activatesOwner=owner_activation(start),
                  chainEndsAtStart=complete, startInput=chain[-1].get('input') if complete else None,
                  steps=[], plotChecks=[], noGestures=start.get('noGestures'), assumptionConflicts=[])
    for op in chain[:-1] if complete else chain:
        step = {k: op[k] for k in ('class', 'input', 'plot', 'storyBool', 'out') if k in op}
        result['steps'].append(step)
        if 'PMCheck' in (op.get('class') or ''):
            result['plotChecks'].append(step)
        if op.get('class') == 'SeqCond_CompareBool' and 'storyBool' in op:
            result['plotChecks'].append(step)
            flag = op['storyBool']
            if flag in (assumptions or {}) and op.get('out') in ('True', 'False'):
                if assumptions[flag] != (op['out'] == 'True'):
                    result['assumptionConflicts'].append(flag)
    return result


def entry_scenarios(conv, assumptions):
    """Only direct story bools are evaluated. Unknown earlier gates can still win."""
    nodes = conv.get('nodes') or []
    entries = []
    stopped = False
    for i in conv.get('starting') or []:
        node = nodes[i] if type(i) is int and 0 <= i < len(nodes) else {}
        index, arg = node.get('conditional'), node.get('conditionalParam')
        gate, passed = 'unknown', None
        if index == -1:
            gate, passed = 'ungated', True
        elif type(index) is int and index >= 0:
            if node.get('fireConditional') is True:
                gate = 'function'
            elif node.get('fireConditional') is False and arg in (0, 1):
                gate = 'bool'
                if index in assumptions:
                    passed = assumptions[index] == arg
        entries.append(dict(entry=i, gate=gate, index=index, param=arg, passes=passed,
                            ambient=node.get('ambient'), replyLinks=len(node['replies']) if 'replies' in node else None,
                            possibleFirst=not stopped and passed is not False))
        stopped |= passed is True
    return entries


def fires_of(start):
    via = start.get('via') or {}
    pkg = start['package']
    out = []
    if via.get('firstOp') and via['firstOp'] != start['path']:
        out.append({'class': 'Engine.SequenceOp', 'text': f"{pkg}.{via['firstOp']}", 'input': int(via.get('firstOpInput') or 0),
                    'what': via.get('firstOpClass') or 'the event\'s first action'})
    out.append({'class': 'Engine.SequenceOp', 'text': f"{pkg}.{start['path']}", 'input': 0, 'what': start.get('startClass') or 'the start'})
    return out


def route_of(game, row, found, opens, levels, nav_dir, scanner, navs, use_nav=True, prediction=None, live=None, near_scene=False,
             engage=None):
    """One scene's route. near_scene (a test that needs the scene held in the world, not the player's way in): the player walks up to
    the scene's people (the stage, else the owner) and the start is fired there, so the presence rules' absence (ABSENT_M) can't send
    it to the 3D screen; the route says so (`nearScene`). engage: the scene ledger's row (scenes.jsonl: `start`, `engageHow`,
    `engageKnown`, research/117 section 6): the player stands where a player starts the scene (by A before its owner, past its
    trigger, before its stage) instead of the route's own guess; a start that is not the player's (`engageKnown` false) keeps it."""
    st = reach_start(row['starts'], None if near_scene else engage)
    out = {'id': f"{game}:{row['key']}", 'key': row['key'], 'name': row['name'], 'game': game, 'kind': row['kind'],
           'hold': row.get('hold', []), 'startFlags': row.get('start', []), 'world': row.get('world', False)}
    if prediction:
        out['opening'] = prediction.get('opening')
        out['markM'] = prediction.get('markM')
    if st is None:
        out.update({'reach': 'none', 'why': 'no start in the scans'})
        return out
    package = st['package']
    token = map_token(package)
    open_map = levels.get(token)
    via = st.get('via') or {}
    ev = via.get('eventClass') or ''
    owner = st.get('ownerAt')
    out.update({'package': package, 'map': token, 'openMap': open_map, 'start': st['path'], 'startClass': st.get('startClass'),
                'event': ev or None, 'owner': owner, 'fires': fires_of(st)})
    if ROMANCE.search(package) or ROMANCE.search(row['key']):
        out.update({'reach': 'refused', 'why': 'a romance scene: never reached by this tool (the standing rule)'})
        return out
    out['prerequisites'] = prerequisites(st)
    at = via.get('originatorAt') if ev in USE_EVENTS | TOUCH_EVENTS else None
    people = st.get('stageAt') or owner
    if near_scene and people:
        at = None   # the use point is not walked to: the scene's people are, and the start fired before them
        out['nearScene'] = True
    if at and ev in USE_EVENTS:
        method = 'use'
    elif at and ev in TOUCH_EVENTS:
        method = 'touch'
    else:
        method = 'fire'
    eng = None
    if engage and not near_scene and engage.get('engageKnown') is not False and engage.get('start'):
        eng = [float(v) for v in engage['start']]
        out['engageHow'] = engage.get('engageHow')
        if engage.get('engageHow') == 'by A' and owner:
            method, at = 'use', owner   # a player walks up to the owner and presses A (the start's OnPlayerActivate or Used)
    out['engage'] = 'ledger' if eng is not None else 'route'
    out['method'] = method
    focus = (people if near_scene and people else None) or at or owner or st.get('stageAt')
    arrival, reach = choose_arrival(package, focus, found, open_map, opens)
    out['reach'] = reach
    if arrival:
        out['arrival'] = {k: arrival[k] for k in ('id', 'save', 'fixture', 'route') if arrival.get(k)}
    if focus is None:
        out['why'] = 'no place: the start names no originator, owner or stage'
        return out
    # Where he stands to start it, and the walk up there.
    if method == 'use':
        talk = 'pawn' in (via.get('originatorClass') or '').lower() or ev == 'BioSeqEvt_OnPlayerActivate'
        dist = STAND_TALK if talk else STAND_USE
        out['use'] = at
        out['useClass'] = via.get('originatorClass')
        back = owner if owner and flat(owner, at) > 50.0 else None
    elif method == 'touch':
        dist = 0.0
        out['use'] = at
        out['useClass'] = via.get('originatorClass')
        back = None
    else:
        dist = STAND_TALK
        back = None
    nav = nav_for(game, open_map, nav_dir, scanner, navs) if use_nav else None
    stand = None
    appr = None
    if nav is not None:
        node = nav.nearest(focus, within=NEAR_NODE + dist)
        if node is not None:
            n = nav.nodes[node]['at']
            # Stand between the thing and the floor's nearest node, `dist` from the thing (on the floor's side of it).
            stand = toward(focus, n, dist) if dist > 0 else [focus[0], focus[1], n[2]]
            stand[2] = n[2]
            if live:
                appr = nav.approach_live(stand, live.get('here'), live.get('visible') or [])
            if appr is None:
                appr = nav.approach(stand, prefer_packages=[package])
    if stand is None:
        # No navigation there (ME3's Citadel has one nav point): a straight line, `dist` before it, from the side the scene faces
        # (the owner's or the stage's facing) or, without one, from the arrival's place.
        if owner and flat(owner, focus) < 50.0:
            yaw = st.get('ownerYaw')          # the owner himself: before him, where he faces
        elif back is not None:
            yaw = yaw_to(focus, back) + 180.0  # a thing used away from the owner: on its side away from the scene
        else:
            yaw = st.get('stageYaw')
        if yaw is None and arrival and arrival.get('location'):
            yaw = yaw_to(focus, arrival['location'])
        yaw = yaw if yaw is not None else 0.0
        stand = ahead(focus, yaw, max(dist, 80.0))
        here = (live or {}).get('here')
        if here and flat(here, stand) <= LINE_WALK_MAX and abs(here[2] - stand[2]) < 300.0:
            # After the arrival, no navigation but the scene within 40 m on the same floor: the stick from where he stands (the
            # level's own streaming draws what it walks into: ME3's CIC to the bridge), never a teleport.
            appr = {'from': 'here', 'fromClass': None, 'teleport': False, 'path': [list(here), stand], 'lengthM': round(flat(here, stand) / 100.0, 1)}
        else:
            appr = {'from': 'line', 'fromClass': None, 'path': [ahead(focus, yaw, max(dist, 80.0) + 600.0), stand], 'lengthM': 6.0}
    if eng is not None:
        # The ledger's engage place: the floor's height there (the nearest node), and the walk up to it.
        stand, appr = None, None
        if nav is not None:
            node = nav.nearest(eng, within=NEAR_NODE + 300.0)
            if node is not None:
                stand = [eng[0], eng[1], nav.nodes[node]['at'][2]]
                if live:
                    appr = nav.approach_live(stand, live.get('here'), live.get('visible') or [])
                if appr is None:
                    appr = nav.approach(stand, prefer_packages=[package])
        if stand is None:
            stand = list(eng)
            here = (live or {}).get('here')
            if here and flat(here, stand) <= LINE_WALK_MAX and abs(here[2] - stand[2]) < 300.0:
                appr = {'from': 'here', 'fromClass': None, 'teleport': False, 'path': [list(here), stand],
                        'lengthM': round(flat(here, stand) / 100.0, 1)}
            else:
                away = yaw_to(focus, stand) if flat(focus, stand) > 1.0 else 0.0
                appr = {'from': 'line', 'fromClass': None, 'path': [ahead(stand, away, 600.0), stand], 'lengthM': 6.0}
    out['stand'] = [round(v, 1) for v in stand]
    # The presence rules at the opening (worldAbsentM): from where he stands, is the scene's owner within reach? Offline only the
    # distance is known (not the sight), so "3d-screen?" is a likely 3D screen, not a sure one.
    if people:  # the owner as the stage places him by the opening (the stage's place, else where the owner stands in the level)
        owner_m = flat(people, stand) / 100.0
        out['ownerM'] = round(owner_m, 1)
        out['presence'] = 'world' if owner_m < ABSENT_M else (
            f'3d-screen? Shepard {owner_m:.0f} m from the owner (over worldAbsentM {ABSENT_M:.0f} m: the 3D screen unless the owner '
            f'sees him; -NearScene walks to the scene instead)')
    out['face'] = round(yaw_to(stand, focus), 1) if flat(stand, focus) > 1.0 else round(st.get('stageYaw') or 0.0, 1)
    eye = stand[2] + 60.0
    out['pitch'] = round(max(-40.0, min(30.0, math.degrees(math.atan2((focus[2] - eye), max(50.0, flat(stand, focus)))))), 1)
    if appr:
        out['approach'] = {'from': appr['from'], 'fromClass': appr['fromClass'], 'fromPackage': appr.get('fromPackage'), 'lengthM': appr['lengthM'],
                           'teleport': appr.get('teleport', True),
                           'path': [[round(v, 1) for v in p] for p in appr['path']]}
    return out


def scenes_of(game, scans, doors, folder):
    """The ledger's rows (tools/scene-ledger.py's census), cached in the output folder by the scans' sizes and times (the census of
    a game reads 100-400 MB: the runner asks for one route at a time)."""
    ledger = _load('scene_ledger', 'scene-ledger.py')
    paths = ledger.scan_files(scans)
    if not paths:
        sys.exit('--scans: no scan files')
    stamp = ';'.join(f'{os.path.basename(p)}:{os.path.getsize(p)}:{int(os.path.getmtime(p))}' for p in paths) + f'|doors:{doors}'
    # The census's own code and the generated tables it reads: a cache made before them is stale (2026-12-05: ME3's cache predated
    # the presence table, so 153 scenes the module puts on the 3D screen were sampled as world scenes).
    deps = [os.path.join(HERE, f) for f in ('scene-ledger.py', 'sequel-scene-census.py', 'conversation-presence.py')]
    deps += glob.glob(os.path.join(ROOT, 'src', 'core', 'vr', '*.inc'))
    stamp += '|code:' + ';'.join(f'{os.path.basename(p)}:{int(os.path.getmtime(p))}' for p in sorted(deps) if os.path.exists(p))
    cache = os.path.join(folder, 'census-cache.json')
    if os.path.exists(cache):
        c = json.load(open(cache, encoding='utf-8'))
        if c.get('stamp') == stamp:
            return c['rows']
    rows = ledger.sequel_census(game, paths, ledger.load_doors(game, doors))
    keep = ('key', 'name', 'kind', 'verdict', 'sequel', 'hold', 'start', 'world', 'starts', 'facts')
    rows = {k: {f: v.get(f) for f in keep} for k, v in rows.items()}
    json.dump({'stamp': stamp, 'rows': rows}, open(cache, 'w', encoding='utf-8'))
    return rows


def option(argv, name, default=None):
    return argv[argv.index(name) + 1] if name in argv and argv.index(name) + 1 < len(argv) else default


def options(argv, name):
    if name not in argv:
        return []
    out = []
    for a in argv[argv.index(name) + 1:]:
        if a.startswith('--'):
            break
        out.append(a)
    return out


def out_dir(argv, game):
    return option(argv, '--out', SD.reach(game))


def preflight_cmd(argv):
    game = option(argv, '--game')
    keys = options(argv, '--scene')
    if game not in GAMES or not keys:
        sys.exit('preflight --game LE2|LE3 --scene <key ...>')
    assumptions = {}
    if argv.count('--assume-bool') > 1 or ('--assume-bool' in argv and not options(argv, '--assume-bool')):
        sys.exit('Supply all assumptions after one --assume-bool')
    for pair in options(argv, '--assume-bool'):
        if not re.fullmatch(r'[0-9]+=[01]', pair):
            sys.exit('Expected --assume-bool <id=0|1 ...>')
        index = int(pair[:-2])
        if index in assumptions:
            sys.exit('Duplicate boolean assumption')
        assumptions[index] = int(pair[-1])
    # The runner cache omits the conversation graph. Read it in memory here.
    ledger = _load('scene_ledger', 'scene-ledger.py')
    paths = ledger.scan_files(options(argv, '--scans') or [SD.scans(game)])
    if not paths:
        sys.exit('--scans: no scan files')
    doors = option(argv, '--doors', SD.doors(game))
    rows = ledger.sequel_census(game, paths, ledger.load_doors(game, doors if os.path.exists(doors) else None))
    unknown = set(keys) - rows.keys()
    if unknown:
        sys.exit('Unknown scene keys: ' + ', '.join(sorted(unknown)))
    engages = ledger_engages(game, argv)
    for key in keys:
        starts = rows[key]['starts']
        if rows[key]['conv'].get('game') != game or any(s.get('game') != game for s in starts):
            sys.exit('Mismatched or missing game in scan for ' + key)
        engage = engages.get(f'{game}:{key}') if '--near-scene' not in argv else None
        chosen = reach_start(starts, engage)
        report = dict(game=game, key=key, status='no-start', alternatives=[])
        if chosen and (ROMANCE.search(chosen['package']) or ROMANCE.search(key)):
            report['status'] = 'refused'
        elif chosen:
            report.update(status='unverified', selected=prerequisites(chosen, assumptions),
                          assumedBools=assumptions, startingEntries=entry_scenarios(rows[key]['conv'], assumptions),
                          ownerTargetUnresolved=by_owner(engage) and not (owner_activation(chosen) and same_binding(chosen, engage)),
                          alternatives=[prerequisites(s, assumptions) for s in starts if s is not chosen])
            if engage and engage.get('package') == chosen['package']:
                report['ledgerCast'] = dict(squadSlots=engage.get('squad'),
                                            actors=[p.get('tag') for p in engage.get('people') or [] if p.get('tag')])
        print(json.dumps(report))
    return 0


def ledger_engages(game, argv):
    engages = {}
    scenes_file = os.path.join(SD.ledger(game), 'scenes.jsonl')
    if os.path.exists(scenes_file) and '--route-stand' not in argv:
        with open(scenes_file, encoding='utf-8') as records:
            for t in records:
                s = json.loads(t)
                engages[s['id']] = {k: s.get(k) for k in ('start', 'engageHow', 'engageKnown', 'package',
                                                          'owner', 'squad', 'people')}
    return engages


def build_routes(argv, only=None):
    game = option(argv, '--game')
    if game not in GAMES:
        sys.exit('--game LE2 or LE3 (ME1: research/99 section 7)')
    folder = out_dir(argv, game)
    os.makedirs(folder, exist_ok=True)
    scans = options(argv, '--scans') or [SD.scans(game)]
    doors = option(argv, '--doors')
    if doors is None and os.path.exists(SD.doors(game)):
        doors = SD.doors(game)
    rows = scenes_of(game, scans, doors, folder)
    preds = {}
    pred_file = os.path.join(SD.ledger(game), 'predictions.jsonl')
    if os.path.exists(pred_file):
        preds = {p['id']: p for p in (json.loads(t) for t in open(pred_file, encoding='utf-8'))}
    # The ledger's engage places (research/117 section 6); --route-stand keeps the route's own guess.
    engages = ledger_engages(game, argv)
    found = arrivals(game, folder)
    opens = [a for a in found if a.get('open')]
    levels = persistent_levels(game)
    scanner = find_scanner(option(argv, '--scanner'))
    navs = {}
    routes = []
    live = None
    if option(argv, '--here') or option(argv, '--visible-file'):
        # The runner after the arrival: where the player stands and what the level draws (`mevr state`, `mevr stream chunks`).
        here = [float(v) for v in option(argv, '--here').split(',')] if option(argv, '--here') else None
        vis = json.load(open(option(argv, '--visible-file'), encoding='utf-8-sig')) if option(argv, '--visible-file') else []
        live = {'here': here, 'visible': vis}
    for key, row in sorted(rows.items()):
        if only and only.lower() not in (key.lower(), row['name'].lower(), row['name'].lower().split('.')[-1]):
            continue
        # The presence table's scenes (sequel verdict `noplace`: the 3D screen by the table) get a route too, flagged: the sweep
        # samples them only when asked by name, to measure `mevr convo noplace presence` (the night of 2026-12-05, research/119).
        noplace = row.get('sequel') == 'noplace'
        if not only and not row.get('world') and not noplace:
            continue
        r = route_of(game, row, found, opens, levels, os.path.join(folder, 'nav'), scanner, navs,
                     use_nav='--no-nav' not in argv, prediction=preds.get(f'{game}:{key}'), live=live,
                     near_scene='--near-scene' in argv, engage=engages.get(f'{game}:{key}'))
        if noplace and not row.get('world'):
            r['noplace'] = True
        routes.append(r)
    return game, folder, routes


def routes_cmd(argv):
    game, folder, routes = build_routes(argv)
    with open(os.path.join(folder, 'routes.jsonl'), 'w', encoding='utf-8', newline='\n') as f:
        for r in routes:
            f.write(json.dumps(r) + '\n')
    reach = collections.Counter(r['reach'] for r in routes)
    method = collections.Counter(r.get('method') for r in routes)
    print(f'{game}: {len(routes)} scenes shown in the world or in the presence table '
          f'({sum(1 for r in routes if r.get("noplace"))} of those); reach: ' + ', '.join(f'{k} {v}' for k, v in reach.most_common()))
    print('  method: ' + ', '.join(f'{k} {v}' for k, v in method.most_common()))
    nav = collections.Counter((r.get('approach') or {}).get('from') == 'line' for r in routes if r.get('approach'))
    print(f'  approach: nav graph {nav[False]}, a straight line (no navigation there) {nav[True]}')
    print(f'-> {folder}\\routes.jsonl (game data: never commit it)')
    return 0


def route_cmd(argv):
    scene = option(argv, '--scene')
    if not scene:
        sys.exit('--scene <key or conversation name>')
    game, folder, routes = build_routes(argv, only=scene)
    if not routes:
        print(json.dumps({'id': f'{game}:{scene}', 'reach': 'none', 'why': 'no such scene in the census'}))
        return 1
    r = routes[0]
    os.makedirs(os.path.join(folder, 'route'), exist_ok=True)
    with open(os.path.join(folder, 'route', re.sub(r'[^A-Za-z0-9_.-]', '_', r['key']) + '.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump(r, f, indent=1)
    print(json.dumps(r))
    return 0


SAMPLE_CLASSES = ('black', 'ride', 'seat', 'pace', 'far', 'action', 'trigger', 'wheel')
REACH_ORDER = {'visible': 0, 'seen': 1, 'loaded': 2, 'open': 3, 'map': 4, 'none': 9, 'refused': 9}


def sample_cmd(argv):
    """Per kind, and per hold class (the named targets: black, ride, seat, a walk-and-talk), the best reachable scenes."""
    game = option(argv, '--game')
    folder = out_dir(argv, game)
    per = int(option(argv, '--per', '2'))
    routes = [json.loads(t) for t in open(os.path.join(folder, 'routes.jsonl'), encoding='utf-8')]
    method_order = {'use': 0, 'touch': 1, 'fire': 2}

    def best(group):
        group = [r for r in group if r['reach'] not in ('none', 'refused') and r.get('stand')]
        group.sort(key=lambda r: (REACH_ORDER.get(r['reach'], 5), method_order.get(r.get('method'), 3), r['key']))
        return group[:per]
    lines = []
    for kind in sorted({r['kind'] for r in routes}):
        for r in best([r for r in routes if r['kind'] == kind]):
            lines.append(f"kind {kind:7} {r['key']:42} reach {r['reach']:8} {r.get('method'):6} {r['arrival']['id'] if r.get('arrival') else '-'}")
    for h in SAMPLE_CLASSES:
        for r in best([r for r in routes if h in r['hold']]):
            lines.append(f"hold {h:7} {r['key']:42} reach {r['reach']:8} {r.get('method'):6} {r['arrival']['id'] if r.get('arrival') else '-'}")
    print('\n'.join(lines))
    return 0


def tally_cmd(argv):
    """The runs' outcomes (results.jsonl, one line per run of tools/scene-reach.ps1) per kind and per failure class."""
    game = option(argv, '--game')
    folder = out_dir(argv, game)
    path = os.path.join(folder, 'results.jsonl')
    if not os.path.exists(path):
        sys.exit(f'no results yet: {path}')
    res = [json.loads(t) for t in open(path, encoding='utf-8') if t.strip()]
    latest = {}
    for r in res:
        latest[r['key']] = r   # a scene's last run counts (a rerun after a fix replaces it)
    by_kind = collections.defaultdict(list)
    for r in latest.values():
        by_kind[r.get('kind', '?')].append(r)
        for h in r.get('hold') or []:
            if h in ('black', 'ride', 'seat', 'far', 'pace'):
                by_kind['hold:' + h].append(r)
    print(f'{game}: {len(latest)} scenes run ({len(res)} runs)')
    for k in sorted(by_kind):
        rs = by_kind[k]
        ok = sum(1 for r in rs if r.get('outcome') == 'started')
        world = sum(1 for r in rs if r.get('outcome') == 'started' and r.get('world'))
        why = collections.Counter(r.get('outcome') for r in rs if r.get('outcome') != 'started')
        print(f'  {k:12} started {ok} of {len(rs)} ({world} first person, {ok - world} on the 3D screen)' +
              (('; ' + ', '.join(f'{w} {n}' for w, n in why.most_common())) if why else ''))
    return 0


BEGINS = re.compile(r'conversation world: conversation (\d+) \((.+?)\) begins: (.+)$')
SCREEN_AFTER = re.compile(r'conversation world: conversation (\d+): (.*): (on the 3D screen.*)$')
# A presence-table scene held for the presence rules (worldNoPlace = presence) that they keep in the world.
OVERHEARD = re.compile(r'conversation world: conversation (\d+): overheard where the player stands')
LOG_CLOCK = re.compile(r'^\[(\d\d):(\d\d):(\d\d)\.\d+\]')


def final_mode(lines, conversation=''):
    """A run's scene mode from the mod's log lines (lane RUNS2): the conversation that began (the first, or the first whose name
    holds `conversation`), its mode at the begin line, and its final mode. The begin line says `shown in the world` before the
    presence rules at the opening have run; when they send it to the 3D screen a moment later (`conversation N: no place for the
    player in this scene (...): on the 3D screen`, procer_illusive_intro_d at 0.35 s) it was never played first person. None when
    nothing began."""
    began = None
    for line in lines:
        m = BEGINS.search(line)
        if m:
            if began:
                break  # the next conversation: this one's mode is settled
            if conversation and conversation not in m.group(2):
                continue
            began = {'serial': m.group(1), 'conversation': m.group(2), 'modeAtBegin': m.group(3).strip(), 'mode': m.group(3).strip()}
            continue
        s = SCREEN_AFTER.search(line)
        if began and s and s.group(1) == began['serial'] and 'shown in the world' in began['mode']:
            why = s.group(2).split(' (')[0]
            began['mode'] = f'on the 3D screen after its begin ({why})'
        o = OVERHEARD.search(line)
        if began and o and o.group(1) == began['serial'] and 'held for the presence rules' in began['mode']:
            began['mode'] = 'shown in the world (overheard where the player stands: worldNoPlace = presence)'
    if began:
        began['world'] = 'shown in the world' in began['mode']
    return began


def mode_cmd(argv):
    """One run's mode, as JSON (tools/le2-halcyon-run/conversation-walk.ps1 at its end: reach.json's `mode` and `world`)."""
    with open(option(argv, '--file'), encoding='utf-8-sig', errors='replace') as f:
        print(json.dumps(final_mode(f.read().splitlines(), option(argv, '--conversation', '') or '')))
    return 0


def modes_cmd(argv):
    """The started runs of results.jsonl judged again from their stretch's log (final_mode): a scene the module sent to the 3D
    screen after its begin line counted as shown in the world before lane RUNS2's fix. --write rewrites results.jsonl."""
    game = option(argv, '--game')
    folder = out_dir(argv, game)
    local = os.environ.get('LOCALAPPDATA', '')
    if option(argv, '--sessions'):
        # Stretches whose results file is gone (a lane's worktree pruned): every run folder's reach.json, judged from the
        # stretch's log in the 15 minutes after the folder was made (the conversation's own begin line, the first of its name).
        res = []
        for session in option(argv, '--sessions').split(','):
            for run in sorted(glob.glob(os.path.join(local, 'MEVR', 'sessions', session, 'conversation-walk-reach-*'))):
                try:
                    with open(os.path.join(run, 'reach.json'), encoding='utf-8-sig') as f:
                        rj = json.load(f)
                except (OSError, ValueError):
                    continue
                if not rj.get('began') or not rj.get('rightScene', True):
                    continue
                stamp = re.search(r'(\d\d)(\d\d)(\d\d)$', run)
                end = (int(stamp.group(1)) * 3600 + int(stamp.group(2)) * 60 + int(stamp.group(3)) + 900) % 86400
                res.append({'key': (rj.get('expect') or rj.get('conversation') or '?'), 'id': rj.get('expect') or '', 'outcome': 'started',
                            'session': session, 'folder': os.path.basename(run), 'mode': rj.get('mode'), 'world': rj.get('world'),
                            'when': 'T%02d:%02d:%02d' % (end // 3600, end % 3600 // 60, end % 60)})
        argv = [a for a in argv if a != '--write']   # (nothing to rewrite: printed only)
    else:
        path = os.path.join(folder, 'results.jsonl')
        res = [json.loads(t) for t in open(path, encoding='utf-8') if t.strip()]
    logs = {}
    changed = 0
    for r in res:
        if r.get('outcome') != 'started' or not r.get('session') or not r.get('folder'):
            continue
        log = os.path.join(local, 'MEVR', 'sessions', r['session'], 'logs', f'{game}MEVR.log')
        if log not in logs:
            try:
                with open(log, encoding='utf-8', errors='replace') as f:
                    logs[log] = f.read().splitlines()
            except OSError:
                logs[log] = None
        if not logs[log]:
            print(f"  {r['key']}: no log {log}")
            continue
        m = re.search(r'(\d\d)(\d\d)(\d\d)$', r['folder'])
        w = re.search(r'T(\d\d):(\d\d):(\d\d)', r.get('when', ''))
        if not m or not w:
            continue
        lo = int(m.group(1)) * 3600 + int(m.group(2)) * 60 + int(m.group(3))
        hi = int(w.group(1)) * 3600 + int(w.group(2)) * 60 + int(w.group(3))

        def inside(line):
            c = LOG_CLOCK.match(line)
            if not c:
                return False
            t = int(c.group(1)) * 3600 + int(c.group(2)) * 60 + int(c.group(3))
            return lo <= t <= hi if lo <= hi else (t >= lo or t <= hi)   # (a run across midnight)
        name = (r.get('id') or r['key']).split(':')[-1]
        mode = final_mode([line for line in logs[log] if inside(line)], name)
        if not mode:
            print(f"  {r['key']} ({r['folder']}): no begin line found in its window")
            continue
        was = r.get('world')
        r['modeAtBegin'] = mode['modeAtBegin']
        r['mode'] = mode['mode']
        r['world'] = mode['world']
        if was != mode['world']:
            changed += 1
            print(f"  {r['key']} ({r['session']} {r['folder']}): world {was} -> {mode['world']}: {mode['mode']}")
        elif option(argv, '--sessions'):
            print(f"  {r['key']} ({r['session']} {r['folder']}): world {mode['world']}: {mode['mode']}")
    print(f'{game}: {changed} started runs judged again ({"written" if "--write" in argv else "not written: --write"})')
    if '--write' in argv and changed:
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            for r in res:
                f.write(json.dumps(r, separators=(',', ':')) + '\n')
    return 0


def main(argv):
    if argv and argv[0] == 'branches':
        return _load('scene_branches', 'scene_branches.py').run(argv[1:], sys.modules[__name__])
    if argv and argv[0] == 'preflight':
        return preflight_cmd(argv[1:])
    cmds = {'routes': routes_cmd, 'route': route_cmd, 'sample': sample_cmd, 'tally': tally_cmd, 'modes': modes_cmd, 'mode': mode_cmd}
    if not argv or argv[0] not in cmds:
        print(__doc__)
        return 2
    return cmds[argv[0]](argv[1:])


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
