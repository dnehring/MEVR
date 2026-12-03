# SPDX-License-Identifier: MIT
"""How a first-person conversation flows, offline and after a run (research/110 section 11; the owner's ask of 2026-12-03:
audit how a scene flows, not only how it starts).

The audit's runners answered every wheel with its first card, so a hub wheel (the investigate replies) looped on its first reply and
the lines behind the others were never played: Lazarus's `procer_vixen_intro_d` played E9-E11 three times in each of three runs and
never reached R11, R14 or R18. This tool reads the conversation's graph from the plain scans (research/98 section 2), the per-line
predictions of `tools/stage-once-plan.py` (its `plan.jsonl`: each line's walk-ins with the verdict the game should give, and its
re-stages) and, after a run, the scene trails (`%LOCALAPPDATA%\\MEVR\\scene-trails`: the entries as shown) and the mod's log (the
walk-in verdicts per entry).

  python -I tools/scene-flow.py graph   --scans scratch\\scn1\\le2 --scene procer_vixen_intro_d
  python -I tools/scene-flow.py targets --scans scratch\\scn1\\le2 --predicted scratch\\walkins\\le2-walk2\\plan.jsonl [--event carry]
  python -I tools/scene-flow.py plan    --scans ... --scene <key> [--predicted ...] [--toward E5,E7 | --event carry] [--start N]
                                        [--out <plan.json>]       (the runner's: conversation-walk.ps1 / scene-reach.ps1 -FlowPlan)
  python -I tools/scene-flow.py report  --scans ... --scene <key> [--predicted ...] [--trail <file>...] [--log <LE2MEVR.log>]
                                        [--plan <plan.json>] [--runner <conversation-walk folder>...] [--json <out>]
  python -I tools/scene-flow.py timeline --trail <file> [--scans ...] [--log <LE2MEVR.log>] [--json [<out>]]

`timeline` reads one trail line by line: each entry shown, its start on the scene's clock (the log's `at T s`), its length, its
speaker, and for each person where they stood at its start and end, the metres walked, the top speed, the pose jumps, facing
decisions, root locks and (with --log) the walk-ins and re-stages logged in it; then the flow's problems between lines (a jump across
a line's start, a walk-in whose body stood still, no spoken line for over 3 s). The trail keeps every line and absorbed event of its
scene but the people's samples and events of only its last 30 s: earlier lines show no positions.

`report` on a scene with no trail (one played on the 3D cinema screen writes none) says what the log and the runner give: the
conversation's begin, its "no place for the player", the picks and its end, and the lines inferred from the runner's replies
(`reply (cover): card C, reply R` in its steer.txt), each reply's later entries listed as alternatives.

The runner's picks (`-Picks cover`, with or without a plan): at each wheel the card whose reply this run took the fewest times,
ties to the plan's rank (the fewest lines to a target line), then the wheel's order; once every card of a wheel was taken, a reply
that ends the conversation. `choose()` here is the same rule, so `plan` prints the lines the runner should play and `report` shows
where the game went another way (a condition, a reply the wheel didn't offer).

Game data stays out of the repository: the scans, the plans and the reports are written under scratch\\ (or the session folder).
"""
import argparse
import glob
import json
import math
import os
import re
import sys
from collections import Counter, defaultdict, deque
from datetime import datetime

AUTO = 'REPLY_AUTOCONTINUE'
INF = 10 ** 9


# ---- the graph -------------------------------------------------------------------------------------------------------------

def find_conversation(scans, key):
    """The scans' conversation record for a scene key (`procer_vixen_intro_d`: `procer_vixen_intro_d_D.procer_vixen_intro_d_dlg`)."""
    files = [scans] if os.path.isfile(scans) else sorted(glob.glob(os.path.join(scans, '*.jsonl')))
    want = key.lower()
    loose = None
    for path in files:
        with open(path, encoding='utf-8') as f:
            for raw in f:
                if want not in raw.lower():
                    continue
                r = json.loads(raw)
                if r.get('kind') != 'conversation' or not isinstance(r.get('nodes'), list):
                    continue
                name = r.get('name', '').lower()
                if name.split('.')[0] in (want + '_d', want) or name.split('.')[-1] in (want + '_dlg', want):
                    return r
                if loose is None and want in name:
                    loose = r
    return loose


class Graph:
    """A conversation's entries (lines) and replies (Shepard's): entry -> replies in the wheel's order, reply -> entries (the
    first whose condition holds plays; the rest are alternatives)."""

    def __init__(self, record):
        self.name = record.get('name', '')
        self.speakers = record.get('speakers', [])
        self.starts = list(record.get('starting', []))
        self.entries = []
        for e in record['nodes']:
            edges = e.get('replyEdges')
            replies = [x['index'] for x in edges] if edges is not None else list(e.get('replies', []))
            self.entries.append({'speaker': e.get('speaker'), 'replies': replies, 'cond': e.get('conditional', -1),
                                 'nonText': bool(e.get('nonText', False))})
        self.replies = [{'type': r.get('type', ''), 'entries': list(r.get('entries', [])), 'cond': r.get('conditional', -1)}
                        for r in record['replyNodes']]

    def speaker(self, e):
        s = self.entries[e]['speaker']
        if isinstance(s, int) and 0 <= s < len(self.speakers):
            return self.speakers[s]
        return {-1: 'owner', -2: 'Shepard', -3: 'Shepard'}.get(s, str(s))

    def wheel(self, e):
        """Does this entry stop at a wheel (a pick)? More than one reply, or one the player answers (not auto-continue)."""
        rs = self.entries[e]['replies']
        return len(rs) > 1 or any(self.replies[r]['type'] != AUTO for r in rs)

    def next_entry(self, r):
        es = self.replies[r]['entries']
        return es[0] if es else None

    def reachable(self, start):
        seen, todo = set(), deque([start])
        while todo:
            e = todo.popleft()
            if e in seen or not 0 <= e < len(self.entries):
                continue
            seen.add(e)
            for r in self.entries[e]['replies']:
                todo.extend(self.replies[r]['entries'])
        return seen

    def distances(self, targets):
        """The fewest lines from each entry to a target (0 at one), through any alternative; reply -> the same from it."""
        dist = {e: (0 if e in targets else INF) for e in range(len(self.entries))}
        changed = True
        while changed:
            changed = False
            for e, ent in enumerate(self.entries):
                for r in ent['replies']:
                    d = min((dist[x] for x in self.replies[r]['entries'] if x in dist), default=INF)
                    if d + 1 < dist[e]:
                        dist[e] = d + 1
                        changed = True
        rank = {}
        for r, rep in enumerate(self.replies):
            d = min((dist[x] for x in rep['entries'] if x in dist), default=INF)
            rank[r] = d if d < INF else None
        return dist, rank

    def ends(self):
        """Replies that end the conversation without another wheel: no entry after them, or an auto-continued run of lines that
        stops (the first alternative each time)."""
        out = set()
        for r in range(len(self.replies)):
            e, seen, ended = self.next_entry(r), set(), False
            while True:
                if e is None:
                    ended = True
                    break
                if e in seen or not 0 <= e < len(self.entries) or self.wheel(e):
                    break
                seen.add(e)
                rs = self.entries[e]['replies']
                if not rs:
                    ended = True
                    break
                e = self.next_entry(rs[0])
            if ended:
                out.add(r)
        return out


# ---- the runner's rule ----------------------------------------------------------------------------------------------------

def choose(cards, taken, rank=None, ends=()):
    """The card a `-Picks cover` runner takes. cards: [(position, reply)] as the wheel offers them; taken: reply -> count this
    run. Once every card was taken, a reply that ends the conversation; else the fewest taken, then the plan's rank (the fewest
    lines to a target; none last), then the wheel's order."""
    if not cards:
        return None
    rank = rank or {}
    all_taken = all(taken.get(r, 0) >= 1 for _, r in cards)
    def k(c):
        rk = rank.get(c[1])
        return (0 if all_taken and c[1] in ends else 1, taken.get(c[1], 0), rk is None, rk if rk is not None else 0, c[0])
    return min(cards, key=k)   # (conversation-walk.ps1's Order-Cards: the same keys in the same order)


def simulate(g, start, rank=None, ends=(), policy='cover', limit=300):
    """The lines the runner plays from a start under its rule, every condition assumed to hold (each reply's first entry)."""
    lines, picks, taken = [], [], Counter()
    e = start
    while e is not None and 0 <= e < len(g.entries) and len(lines) < limit:
        lines.append(e)
        rs = g.entries[e]['replies']
        if not rs:
            break
        if g.wheel(e):
            cards = list(enumerate(rs))
            c = cards[0] if policy == 'first' else choose(cards, taken, rank, ends)
            taken[c[1]] += 1
            picks.append((e, c[0], c[1]))
            r = c[1]
        else:
            r = rs[0]
        e = g.next_entry(r)
    return lines, picks


# ---- the predictions (stage-once-plan.py's plan.jsonl) ---------------------------------------------------------------------

def load_predicted(path, key=None):
    rows = {}
    if not path:
        return rows
    with open(path, encoding='utf-8') as f:
        for raw in f:
            if key and key not in raw:
                continue
            r = json.loads(raw)
            if key is None or r.get('key') == key:
                rows[r['key']] = r
    return rows


def entry_of(line):
    m = re.match(r'E(\d+)$', str(line))
    return int(m.group(1)) if m else None


def predicted_events(row):
    """Each predicted event by entry: walk-ins (`walkIn` carry / stand / unknown) and real re-stages."""
    out = defaultdict(list)
    for l in (row or {}).get('locks', []):
        e = entry_of(l.get('line'))
        if e is not None and l.get('walkIn'):
            out[e].append({'kind': 'walk-in', 'actor': l.get('actor'), 'verdict': l['walkIn'], 'why': l.get('walkInWhy'),
                           'walkM': round((l.get('cm') or 0) / 100.0, 2), 'markM': round((l.get('markCm') or 0) / 100.0, 2),
                           'ratio': l.get('ratio')})
    for v in (row or {}).get('verdicts', []):
        e = entry_of(v.get('line'))
        if e is not None and v.get('kind') == 'real':
            out[e].append({'kind': 're-stage', 'actor': v.get('actor'), 'verdict': 'real', 'why': v.get('why'),
                           'moveM': v.get('moveM')})
    return out


# ---- after a run: the trails and the log ---------------------------------------------------------------------------------

WALKIN = re.compile(r'\[(?P<clock>[\d:.]+)\] \[\w+\] conversation world: walk-in: (?P<who>\S+) at (?P<t>[\d.]+) s '
                    r'\(entry (?P<entry>-?\d+), shot (?P<shot>\d+)\): (?P<detail>.*)')
RESTAGE = re.compile(r'\[(?P<clock>[\d:.]+)\] \[\w+\] conversation world: re-stage: (?P<who>\S+) at (?P<t>[\d.]+) s '
                     r'\(entry (?P<entry>-?\d+), shot (?P<shot>\d+)\): (?P<detail>.*)')
OFFMARK = re.compile(r'\[(?P<clock>[\d:.]+)\] \[\w+\] conversation world: walk-in: (?P<who>\S+) OFF ITS MARK: arrived (?P<cm>\d+) cm')
BEGINS = re.compile(r'\[(?P<clock>[\d:.]+)\] \[\w+\] conversation world: conversation (?P<n>\d+) \((?P<name>[^)]*)\) begins'
                    r'(?:: (?P<how>.*))?')
ENDS = re.compile(r'\[(?P<clock>[\d:.]+)\] \[\w+\] conversation world: walk-ins: conversation (?P<n>\d+): worldPoseWalkIn (?P<mode>\w+)')
# The scene's own end (End: before the walk-ins' line above, which only a scene held in the world logs), its "no place for the
# player" (the 3D cinema screen) and the console's picks (`mevr convo pick P`: the wheel's position, not the reply).
ENDED = re.compile(r'\[(?P<clock>[\d:.]+)\] \[\w+\] conversation world: conversation (?P<n>\d+) ends(?: \((?P<why>[^)]*)\))?')
NOPLACE = re.compile(r'\[(?P<clock>[\d:.]+)\] \[\w+\] conversation world: conversation (?P<n>\d+): no place for the player in this '
                     r'scene (?P<rest>.*)')
PICK = re.compile(r'\[(?P<clock>[\d:.]+)\] \[\w+\] console: mevr convo pick (?P<asked>\d+) -> conversation world: picked position '
                  r'(?P<position>\d+) at wheel location (?P<location>\d+): called')
# The runner's (conversation-walk.ps1's Pick-Card) note of a card picked: its steer.txt.
STEER_PICK = re.compile(r'(?:(?P<clock>\d{1,2}:\d\d:\d\d(?:\.\d+)?) )?reply \((?P<policy>[\w-]+)\): card (?P<card>\d+), '
                        r'reply (?P<reply>\d+) \(')


def observed_verdict(detail):
    d = detail
    for pat, v in (('carried to its mark', 'carry'), ('arrived after', 'arrived'), ('cut short', 'cut short'),
                   ('played as the game made it', 'as made'), ('it stands until the walk arrives', 'stand'),
                   ('played on the spot', 'on the spot'), ('held still', 'hold')):
        if pat in d:
            return v
    return 'other'


def read_log(path, key):
    """The log's conversations of this scene: each {n, begins, how, ends, mode, ended, endWhy, noPlace, walkins: [...], offMark,
    restages, picks}. `ends`/`mode`: the walk-ins' line (a scene held in the world); `ended`: the scene's own end line (any scene).
    An OFF ITS MARK line goes with the person's next walk-in line too (its arrival: `offMarkCm`)."""
    plays, open_, closing, pending_off = [], {}, {}, {}
    if not path or not os.path.exists(path):
        return plays
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = BEGINS.search(line)
            if m:
                closing.clear()  # (an ended scene's walk-ins line comes right after its end, before anything begins)
                if key.lower() in m.group('name').lower():
                    open_[m.group('n')] = {'n': int(m.group('n')), 'name': m.group('name'), 'begins': m.group('clock'),
                                           'how': (m.group('how') or '').strip(), 'walkins': [], 'offMark': [], 'restages': [],
                                           'picks': [], 'noPlace': None}
                    plays.append(open_[m.group('n')])
                continue
            if not open_ and not closing:
                continue
            m = ENDS.search(line)
            if m:
                p = open_.pop(m.group('n'), None) or closing.pop(m.group('n'), None)
                if p is not None:
                    p['ends'] = m.group('clock')
                    p['mode'] = m.group('mode')
                continue
            if not open_:
                continue
            m = ENDED.search(line)
            if m:
                if m.group('n') in open_:
                    p = open_.pop(m.group('n'))
                    p['ended'] = m.group('clock')
                    p['endWhy'] = m.group('why') or ''
                    closing[m.group('n')] = p
                continue
            m = WALKIN.search(line)
            if m:
                w = {'who': m.group('who'), 'at': float(m.group('t')), 'entry': int(m.group('entry')),
                     'verdict': observed_verdict(m.group('detail')), 'detail': m.group('detail')}
                if m.group('who') in pending_off:
                    w['offMarkCm'] = pending_off.pop(m.group('who'))
                for p in open_.values():
                    p['walkins'].append(dict(w))
                continue
            m = OFFMARK.search(line)
            if m:
                pending_off[m.group('who')] = int(m.group('cm'))
                for p in open_.values():
                    p['offMark'].append({'who': m.group('who'), 'cm': int(m.group('cm'))})
                continue
            m = RESTAGE.search(line)
            if m:
                for p in open_.values():
                    p['restages'].append({'who': m.group('who'), 'at': float(m.group('t')), 'entry': int(m.group('entry')),
                                          'detail': m.group('detail')})
                continue
            m = NOPLACE.search(line)
            if m:
                for p in open_.values():
                    if p['n'] == int(m.group('n')) and p['noPlace'] is None:
                        p['noPlace'] = dict(no_place(m.group('rest')), clock=m.group('clock'))
                continue
            m = PICK.search(line)
            if m:
                for p in open_.values():
                    p['picks'].append({'clock': m.group('clock'), 'position': int(m.group('position')),
                                       'location': int(m.group('location'))})
    return plays


def no_place(rest):
    """`(<why>): <what then>` of a "no place for the player in this scene" line (the why has parentheses of its own)."""
    rest = rest.strip()
    why, sep, then = rest.rpartition('): ')
    if not sep:
        return {'why': rest.strip('()'), 'then': ''}
    return {'why': why[1:] if why.startswith('(') else why, 'then': then}


def day_seconds(clock):
    """`HH:MM:SS(.mmm)` -> seconds into the day (None when it isn't one)."""
    m = re.match(r'(\d{1,2}):(\d\d):(\d\d(?:\.\d+)?)$', str(clock or ''))
    return int(m.group(1)) * 3600 + int(m.group(2)) * 60 + float(m.group(3)) if m else None


def read_trail(path, key):
    with open(path, encoding='utf-8') as f:
        t = json.load(f)
    scenes = [s for s in t.get('scenes', []) if key.lower() in s.get('conversation', '').lower()]
    if not scenes:
        return None
    s = scenes[-1]['scene']
    return {'path': path, 'written': t.get('written', ''), 'lines': [l['entry'] for l in t.get('lines', []) if l.get('scene') == s],
            'people': {p['name']: p.get('tag', '') for p in t.get('people', []) if p.get('scene') == s},
            'absorbed': [a for a in t.get('absorbed', []) if a.get('scene') == s]}


def trails_for(key, folder=None):
    folder = folder or os.path.join(os.environ.get('LOCALAPPDATA', ''), 'MEVR', 'scene-trails')
    return sorted(glob.glob(os.path.join(folder, f'*-{key}.json')))


def pair(trail, plays):
    """The log's play of this trail: the one whose end line is nearest the trail's writing (within 10 s)."""
    try:
        written = datetime.strptime(trail['written'], '%Y-%m-%d %H:%M:%S')
    except ValueError:
        return None
    best, gap = None, 11.0
    for p in plays:
        if 'ends' not in p:
            continue
        end = datetime.strptime(p['ends'].split('.')[0], '%H:%M:%S').replace(year=written.year, month=written.month, day=written.day)
        d = abs((end - written).total_seconds())
        if d < gap:
            best, gap = p, d
    return best


def reply_between(g, a, b):
    """The reply of entry a whose entries lead to entry b (straight, or through lines not shown: Shepard's, non-text): (a, its
    card position, reply, lines skipped), or None."""
    if not 0 <= a < len(g.entries):
        return None
    for pos, r in enumerate(g.entries[a]['replies']):
        todo, seen = deque((x, 0) for x in g.replies[r]['entries']), set()
        while todo:
            e, depth = todo.popleft()
            if e == b:
                return (a, pos, r, depth)
            if e in seen or depth > 3 or not 0 <= e < len(g.entries) or g.wheel(e):
                continue
            seen.add(e)
            for r2 in g.entries[e]['replies']:
                todo.extend((x, depth + 1) for x in g.replies[r2]['entries'])
    return None


def infer_picks(g, lines):
    """The replies taken between the lines as shown: for each consecutive pair a -> b, the reply of a whose entries lead to b
    (straight, or through lines not shown: Shepard's, non-text)."""
    picks, gaps = [], 0
    for a, b in zip(lines, lines[1:]):
        found = reply_between(g, a, b)
        if found is None:
            gaps += 1
        elif g.wheel(a):
            picks.append(found)
    return picks, gaps


def tag_of(who, people):
    return people.get(who, '')


def judge_events(pred, played, walkins, people, restages=()):
    """Each predicted event against what the game logged at its entry (the person by its tag)."""
    rows = []
    for e in sorted(pred):
        for ev in pred[e]:
            row = dict(ev, entry=e, played=e in played)
            if ev['kind'] == 're-stage':
                seen = [x for x in restages if x['entry'] == e]
                row['observed'] = [x['detail'][:80] for x in seen]
                row['judged'] = 'not reached' if not row['played'] else 'seen' if seen else 'no re-stage logged at its entry'
            if ev['kind'] == 'walk-in':
                seen = [w for w in walkins if w['entry'] == e and tag_of(w['who'], people).lower() == str(ev['actor']).lower()]
                seen = seen or [w for w in walkins if w['entry'] == e]
                row['observed'] = [w['verdict'] for w in seen]
                want = ev['verdict']
                got = set(row['observed'])
                if not row['played']:
                    row['judged'] = 'not reached'
                elif not got:
                    row['judged'] = 'no walk-in logged'
                elif want == 'carry':
                    row['judged'] = ('as predicted' if 'carry' in got else
                                     'out of sight (as made)' if got == {'as made'} else 'NOT CARRIED')
                elif want == 'stand':
                    row['judged'] = 'as predicted' if got & {'stand', 'as made'} else 'OTHER'
                else:
                    row['judged'] = 'unknown offline'
            rows.append(row)
    return rows


# ---- the timeline: one trail line by line ---------------------------------------------------------------------------------

UNITS_PER_M = 100.0   # (world units are centimetres)
JUMP_STEP_M = 0.3     # a move between two samples this long ...
JUMP_MPS = 3.0        # ... and this fast is no walk: a pop or a teleport (a jump)
SMOOTH_S = 0.5        # speeds and the metres walked over windows this long (the pelvis's sway averaged out) ...
SWAY_M = 0.03         # ... a window's move under this is sway, not a walk
STILL_MPS = 0.1       # under this the body stands ...
STILL_S = 1.0         # ... and this long while a walk-in names the person: its legs walked on the spot
WALK_MPS = 1.0        # a walk-in's walk covers its metres at about this: the window its body must move in
FLOW_JUMP_M = 1.0     # jumps adding up past this across a line's start
GAP_S = 3.0           # no spoken line for this long
LOCK_WALK_CM = 50.0   # a root lock this wide with no walk-in line of the person in its line: a walk-in held (worldPoseWalkIn lock)
# Facing decisions the trail keeps twice (its events of the last 30 s and the scene's absorbed events): counted from the absorbed.
ABSORBED_FACING = {'facing kept', 'facing held', 'facing eased', 'facing cheat dropped', 'facing deferred', 'facing out of sight'}
EVENT_VERDICT = {'walk-in carried': 'carry', 'walk-in stood': 'stand', 'walk-in as made': 'as made', 'walk-in arrived': 'arrived',
                 'walk-in cut short': 'cut short'}
WALK_STARTS = {'carry', 'as made', 'on the spot', 'root lock'}   # (a stand holds the body still by design; arrived/cut short end)


def scene_key(conversation, path=''):
    """`BioConversation procer_vixen_intro_d_D.procer_vixen_intro_d_dlg` -> `procer_vixen_intro_d` (else the ring file's name)."""
    tail = conversation.split('.')[-1] if '.' in conversation else ''
    if tail.lower().endswith('_dlg'):
        return tail[:-4]
    base = os.path.splitext(os.path.basename(path))[0]
    parts = base.split('-', 3)
    return parts[3] if len(parts) == 4 else base


def load_trail_scene(path):
    """The trail's scene held last (the one its lines and absorbed events are of), every time on the scene's clock: seconds since
    it began, as the log's `at T s` (the trail's own are seconds before its writing). Places in metres."""
    with open(path, encoding='utf-8') as f:
        t = json.load(f)
    lines = t.get('lines', [])
    scenes = t.get('scenes', [])
    serial = t.get('ended') or (lines[-1]['scene'] if lines else (scenes[-1]['scene'] if scenes else 0))
    sc = next((s for s in scenes if s.get('scene') == serial), {})
    mine = [l for l in lines if l.get('scene') == serial]
    zero = sc.get('startS')
    if zero is None:
        zero = min((l['t'] for l in mine), default=0.0)
    at = lambda x: round(x - zero, 2)
    people = []
    for p in t.get('people', []):
        if p.get('scene') != serial:
            continue
        samples = []
        for r in sorted(p.get('rows', []), key=lambda r: r[0]):
            s = {'at': at(r[0]), 'x': r[1] / UNITS_PER_M, 'y': r[2] / UNITS_PER_M, 'z': r[3] / UNITS_PER_M, 'yaw': r[4],
                 'pelvis': (r[5] / UNITS_PER_M, r[6] / UNITS_PER_M) if len(r) > 6 and r[5] is not None else None,
                 'entry': r[11] if len(r) > 11 else None}
            samples.append(s)
        jumps = jumps_of(samples)
        people.append({'name': p.get('name', '?'), 'tag': p.get('tag', ''), 'samples': samples, 'jumps': jumps,
                       'speeds': speeds_of(samples, [j['at'] for j in jumps])})
    return {'path': path, 'written': t.get('written', ''), 'why': t.get('why', ''), 'game': t.get('game', ''), 'serial': serial,
            'conversation': sc.get('conversation', ''), 'key': scene_key(sc.get('conversation', ''), path),
            'endS': at(0.0), 'keptS': t.get('seconds'),
            'lines': [{'entry': l['entry'], 'at': at(l['t'])} for l in mine], 'people': people,
            'events': [dict(e, at=at(e['t'])) for e in t.get('events', []) if e.get('scene') == serial],
            'absorbed': [dict(a, at=at(a['t'])) for a in t.get('absorbed', []) if a.get('scene') == serial]}


def body_move(a, b, vertical=False):
    """How far the body moved from sample a to b (m): the pawn's move plus the pelvis's off it (the mesh's root motion). The trail
    has no rotation of the mesh against the pawn, so the two add up: exact while one of them stands still."""
    if vertical:
        d = math.dist((a['x'], a['y'], a['z']), (b['x'], b['y'], b['z']))
    else:
        d = math.hypot(b['x'] - a['x'], b['y'] - a['y'])
    if a.get('pelvis') and b.get('pelvis'):
        d += math.hypot(b['pelvis'][0] - a['pelvis'][0], b['pelvis'][1] - a['pelvis'][1])
    return d


def jumps_of(samples):
    """The moves no body walks: farther than JUMP_STEP_M and faster than JUMP_MPS between two samples."""
    out = []
    for a, b in zip(samples, samples[1:]):
        dt = b['at'] - a['at']
        d = body_move(a, b, vertical=True)
        if d > JUMP_STEP_M and (dt <= 0 or d / dt > JUMP_MPS):
            out.append({'at': b['at'], 'm': round(d, 2), 'dt': round(max(dt, 0.0), 2)})
    return out


def speeds_of(samples, jump_times):
    """Each sample's body speed over the SMOOTH_S before it (m/s; None at the first and across a jump)."""
    out, j = [], 0
    for k, b in enumerate(samples):
        while j < k and samples[j]['at'] < b['at'] - SMOOTH_S - 1e-6:
            j += 1
        a = samples[j]
        dt = b['at'] - a['at']
        if j == k or dt <= 0 or any(a['at'] < x <= b['at'] for x in jump_times):
            out.append(None)
        else:
            out.append(body_move(a, b) / dt)
    return out


def walked(person, t0, t1):
    """The body's metres walked in [t0, t1): its moves over SMOOTH_S windows, sway and jumps left out."""
    span = [s for s in person['samples'] if t0 <= s['at'] < t1]
    jump_times = [j['at'] for j in person['jumps']]
    total, prev = 0.0, (span[0] if span else None)
    for s in span[1:]:
        if s['at'] - prev['at'] < SMOOTH_S - 1e-6 and s is not span[-1]:
            continue
        if not any(prev['at'] < x <= s['at'] for x in jump_times):
            d = body_move(prev, s)
            if d >= SWAY_M:
                total += d
        prev = s
    return total


def place_of(s):
    out = {'x': round(s['x'], 2), 'y': round(s['y'], 2), 'yaw': round((s['yaw'] + 180.0) % 360.0 - 180.0)}
    if s.get('pelvis'):
        off = math.hypot(*s['pelvis'])
        if off >= 0.3:
            out['bodyOffM'] = round(off, 2)   # the pelvis this far off its pawn (root motion, or lying down)
    return out


def motion_in(person, t0, t1):
    """Where the person stood at the start and end of [t0, t1), the metres walked, the top speed, the jumps; None unsampled."""
    span = [(s, v) for s, v in zip(person['samples'], person['speeds']) if t0 <= s['at'] < t1]
    if not span:
        return None
    first, last = span[0][0], span[-1][0]
    out = {'from': place_of(first), 'to': place_of(last), 'walkedM': round(walked(person, t0, t1), 2),
           'topMps': round(max((v for _, v in span if v is not None), default=0.0), 2),
           'jumps': [j for j in person['jumps'] if t0 <= j['at'] < t1]}
    if first['at'] > t0 + 0.25:
        out['sampledFrom'] = first['at']
    return out


def still_run(person, t0, t1):
    """The longest stretch in [t0, t1] the body stood (its speed under STILL_MPS), in seconds; None when not sampled there."""
    start, best, seen = None, 0.0, False
    for s, v in zip(person['samples'], person['speeds']):
        if not t0 <= s['at'] <= t1:
            continue
        if v is None:
            start = None
            continue
        seen = True
        if v < STILL_MPS:
            start = s['at'] if start is None else start
            best = max(best, s['at'] - start)
        else:
            start = None
    return round(best, 2) if seen else None


def walk_metres(detail):
    m = re.search(r'a ([\d.]+) m walk', detail or '')
    return float(m.group(1)) if m else None


def walk_ins_of(trail, play):
    """The scene's walk-ins: the log's lines (its play paired with the trail), else the trail's own events (its last 30 s)."""
    items = []
    for w in (play or {}).get('walkins', []):
        items.append({'who': w['who'], 'at': w['at'], 'verdict': w['verdict'], 'walkM': walk_metres(w['detail']), 'source': 'log',
                      'offMarkCm': w.get('offMarkCm'), 'entry': w.get('entry')})
    for e in trail['events']:
        v = EVENT_VERDICT.get(e.get('what'))
        if v is None or any(x['who'] == e['who'] and abs(x['at'] - e['at']) < 0.3 for x in items if x['source'] == 'log'):
            continue
        items.append({'who': e['who'], 'at': e['at'], 'verdict': v, 'walkM': walk_metres(e.get('detail')), 'source': 'trail',
                      'offMarkCm': None})
    return sorted(items, key=lambda x: x['at'])


EDGE_S = 1.0   # a log line's time and the trail's line start round apart: a walk-in this near a line's edges may be that line's


def place_walk_ins(walkins, lines, end_s):
    """Each walk-in's line (`line`: its index in the trail's lines). The log's name their entry: the line of that entry whose time
    holds it, give or take EDGE_S at its edges (nearest first), so a walk-in logged as its line begins isn't the line before's;
    else (the trail's own, or an entry the trail didn't show then) the line whose time holds it."""
    spans = [(l['entry'], l['at'], lines[i + 1]['at'] if i + 1 < len(lines) else max(end_s, l['at'])) for i, l in enumerate(lines)]
    for w in walkins:
        by_entry = [(min(abs(w['at'] - t0), abs(w['at'] - t1)) if not t0 <= w['at'] < t1 else 0.0, i)
                    for i, (e, t0, t1) in enumerate(spans)
                    if w.get('entry') is not None and e == w['entry'] and t0 - EDGE_S <= w['at'] < t1 + EDGE_S]
        by_time = [i for i, (_, t0, t1) in enumerate(spans) if t0 <= w['at'] < t1]
        w['line'] = min(by_entry)[1] if by_entry else by_time[0] if by_time else None
    return walkins


def notes_of(trail, play, who, t0, t1, walkins, line=None):
    """What the trail and the log say of one person in [t0, t1) (line `line`), compact: walk-ins, re-stages, pose jumps, root
    locks, facings."""
    notes = []
    for w in walkins:
        if w['who'] == who and (w['line'] == line if line is not None and 'line' in w else t0 <= w['at'] < t1):
            notes.append(f'walk-in {w["verdict"]}' + (f' {w["walkM"]:.2f} m' if w['walkM'] else '') +
                         (' (trail)' if w['source'] == 'trail' else '') +
                         (f', OFF ITS MARK {w["offMarkCm"]} cm' if w.get('offMarkCm') else ''))
    for r in (play or {}).get('restages', []):
        if r['who'] == who and t0 <= r.get('at', -1) < t1:
            notes.append('re-stage: ' + r['detail'][:60])
    jumps, counted = [], Counter()
    for e in trail['events']:
        if e.get('who') != who or not t0 <= e['at'] < t1 or e.get('what') in EVENT_VERDICT or e.get('what') in ABSORBED_FACING:
            continue
        if e['what'] in ('pose-jump', 'jump out of sight'):
            jumps.append(e['what'].replace('-', ' ') + ' ' + e.get('detail', '').split(' (')[0])
        else:
            counted[e['what']] += 1
    notes += jumps[:2] + ([f'+{len(jumps) - 2} pose jumps'] if len(jumps) > 2 else [])
    locks, wide, facing, degs, blends = [], [], Counter(), defaultdict(float), 0
    for x in trail['absorbed']:
        if x.get('who') != who or not t0 <= x['at'] < t1:
            continue
        k = x.get('kind', '')
        if k == 'root lock':
            locks.append(f'root lock {x.get("cm") or 0:.0f} cm')
        elif k == 'refused':
            wide.append(f'too wide to blend {x.get("gapCm") or x.get("cm") or 0:.0f} cm')
        elif k == 'pose blend':
            blends += 1
        elif k.startswith('facing'):
            facing[k] += 1
            degs[k] = max(degs[k], x.get('deg') or 0.0)
    notes += locks[:3] + ([f'+{len(locks) - 3} root locks'] if len(locks) > 3 else []) + wide[:2]
    notes += [f'{k} {n}' + (f' ({degs[k]:.0f} deg)' if degs[k] else '') for k, n in sorted(facing.items())]
    notes += [f'{k} {n}' for k, n in sorted(counted.items())]
    if blends:
        notes.append(f'pose blends {blends}')
    return notes


def build_timeline(trail, g=None, play=None):
    """The scene line by line (each person's motion and notes) and its flow's problems (flags)."""
    lines, rows, flags = trail['lines'], [], []
    walkins = place_walk_ins(walk_ins_of(trail, play), lines, trail['endS'])
    by_tag = {p['tag'].lower(): p['name'] for p in trail['people'] if p['tag']}
    for i, l in enumerate(lines):
        t0 = l['at']
        t1 = lines[i + 1]['at'] if i + 1 < len(lines) else max(trail['endS'], t0)
        e = l['entry']
        row = {'index': i, 'entry': e, 'at': t0, 'seconds': round(t1 - t0, 2), 'people': {}}
        if g is not None and 0 <= e < len(g.entries):
            row['speaker'] = g.speaker(e)
            if by_tag.get(str(row['speaker']).lower()):
                row['speakerName'] = by_tag[str(row['speaker']).lower()]
            row['wheel'] = g.wheel(e)
            row['nonText'] = g.entries[e]['nonText']
            if row['wheel'] and i + 1 < len(lines):
                found = reply_between(g, e, lines[i + 1]['entry'])
                if found:
                    row['reply'], row['card'] = found[2], found[1]
        for p in trail['people']:
            mo = motion_in(p, t0, t1)
            notes = notes_of(trail, play, p['name'], t0, t1, walkins, i)
            if mo or notes:
                row['people'][p['name']] = dict(mo or {'sampled': False}, notes=notes)
        # A root lock wide enough to be a walk-in's start, with no walk-in line of that person in this line (the lock mode).
        mine = [w for w in walkins if w['line'] == i]
        named = {w['who'] for w in mine}
        held = [{'who': x['who'], 'at': x['at'], 'verdict': 'root lock', 'walkM': (x.get('cm') or 0) / 100.0, 'source': 'trail'}
                for x in trail['absorbed'] if x.get('kind') == 'root lock' and (x.get('cm') or 0) >= LOCK_WALK_CM
                and t0 <= x['at'] < t1 and x.get('who') not in named]
        for w in mine + held:
            p = next((q for q in trail['people'] if q['name'] == w['who']), None)
            if p is None or w['verdict'] not in WALK_STARTS:
                continue
            until = w['at'] + max(1.5, (w['walkM'] or 3.0) / WALK_MPS)
            still = still_run(p, w['at'], until)
            if still is not None and still > STILL_S:
                flags.append({'kind': 'still', 'line': i, 'entry': e, 'who': w['who'], 'at': w['at'], 'stillS': still,
                              'verdict': w['verdict'], 'walkM': w['walkM']})
        rows.append(row)
    # Jumps across a line's start: the moves no body walks, from just before the line to half a second into it.
    for i in range(1, len(lines)):
        b = lines[i]['at']
        until = min(b + 0.6, lines[i + 1]['at'] - 0.15) if i + 1 < len(lines) else b + 0.6
        for p in trail['people']:
            js = [j for j in p['jumps'] if b - 0.15 <= j['at'] <= until]
            m = sum(j['m'] for j in js)
            if m > FLOW_JUMP_M:
                flags.append({'kind': 'jump', 'line': i, 'entry': lines[i]['entry'], 'from': lines[i - 1]['entry'], 'who': p['name'],
                              'at': js[0]['at'], 'm': round(m, 2)})
    # No spoken line for over GAP_S: before the first line, entries of none (-1) and non-text entries (with the scans) in a row.
    if lines and lines[0]['at'] > GAP_S:
        flags.append({'kind': 'gap', 'line': 0, 'at': 0.0, 'seconds': lines[0]['at'], 'entries': [], 'why': 'before the first line'})
    run = []
    for row in rows + [None]:
        if row is not None and (row['entry'] < 0 or row.get('nonText')):
            run.append(row)
            continue
        if run and sum(r['seconds'] for r in run) > GAP_S:
            flags.append({'kind': 'gap', 'line': run[0]['index'], 'at': run[0]['at'],
                          'seconds': round(sum(r['seconds'] for r in run), 2), 'entries': [r['entry'] for r in run],
                          'why': 'no line shown or non-text lines'})
        run = []
    flags.sort(key=lambda f: (f['line'], f['at']))
    return {'trail': os.path.basename(trail['path']), 'written': trail['written'], 'why': trail['why'], 'scene': trail['key'],
            'conversation': trail['conversation'], 'serial': trail['serial'], 'seconds': trail['endS'], 'keptS': trail['keptS'],
            'sampled': [min((s['at'] for p in trail['people'] for s in p['samples']), default=None),
                        max((s['at'] for p in trail['people'] for s in p['samples']), default=None)],
            'people': [{'name': p['name'], 'tag': p['tag']} for p in trail['people']],
            'log': {'n': play['n'], 'mode': play.get('mode'), 'walkins': len(play['walkins']), 'restages': len(play['restages'])}
            if play else None,
            'lines': rows, 'flags': flags}


def flag_text(f):
    if f['kind'] == 'jump':
        return f'{f["who"]}: a {f["m"]:.2f} m jump across the start of E{f["entry"]} (from E{f["from"]}) at {f["at"]:.1f} s'
    if f['kind'] == 'still':
        return (f'{f["who"]}: stood {f["stillS"]:.1f} s after its walk-in at {f["at"]:.1f} s ({f["verdict"]}'
                + (f', a {f["walkM"]:.2f} m walk' if f.get('walkM') else '') + '): the legs walked on the spot?')
    return (f'no spoken line for {f["seconds"]:.1f} s from {f["at"]:.1f} s ({f["why"]}'
            + (': ' + ' '.join(f'E{e}' for e in f['entries']) if f['entries'] else '') + ')')


def print_timeline(tl):
    a, b = tl['sampled']
    print(f'{tl["scene"]}: conversation {tl["serial"]} of {tl["trail"]} (written {tl["written"]}, {tl["why"]}): {tl["seconds"]:.1f} s, '
          f'{len(tl["lines"])} lines')
    print(f'  {tl["conversation"]}; people: ' + (', '.join(f'{p["name"]} ({p["tag"]})' for p in tl['people']) or 'none sampled'))
    print('  samples ' + (f'{a:.1f}-{b:.1f} s' if a is not None else 'none') +
          f' (the trail keeps its people\'s last {tl["keptS"] or 30:.0f} s; every line and absorbed event); times: seconds into the '
          'scene; places: (x, y) m and yaw deg; walked and top speed: the body\'s (pawn + pelvis)')
    if tl['log']:
        lg = tl['log']
        print(f'  log: conversation {lg["n"]}, worldPoseWalkIn {lg["mode"] or "?"}, {lg["walkins"]} walk-in and {lg["restages"]} '
              f're-stage lines')
    width = max([len(n) for r in tl['lines'] for n in r['people']] + [8])
    flags = defaultdict(list)
    for f in tl['flags']:
        flags[f['line']].append(f)
    for r in tl['lines']:
        who = r.get('speaker', '')
        if r.get('speakerName'):
            who += f' ({r["speakerName"]})'
        marks = (' WHEEL' if r.get('wheel') else '') + (' non-text' if r.get('nonText') else '')
        if 'reply' in r:
            marks += f' -> R{r["reply"]} (card {r["card"]})'
        print(f'E{r["entry"]:<4} {r["at"]:6.1f} s {r["seconds"]:5.1f} s  {who}{marks}'.rstrip())
        for f in flags.get(r['index'], []):
            if f['kind'] == 'gap':
                print('  ! ' + flag_text(f))
        if not r['people']:
            print('    (no samples or events)')
        for name, p in r['people'].items():
            if p.get('sampled') is False:
                text = 'not sampled'
            else:
                fr, to = p['from'], p['to']
                at = lambda q: (f'({q["x"]:.2f}, {q["y"]:.2f}) {q["yaw"]}' +
                                (f', body {q["bodyOffM"]:.2f} m off' if 'bodyOffM' in q else ''))
                text = (f'{at(fr)} -> {at(to) if to != fr else "same"}; {p["walkedM"]:.2f} m, top {p["topMps"]:.1f} m/s'
                        + (f' (sampled from {p["sampledFrom"]:.1f} s)' if 'sampledFrom' in p else ''))
                text += ''.join(f'; jump {j["m"]:.2f} m at {j["at"]:.1f} s' for j in p['jumps'][:3])
            print(f'    {name:<{width}} ' + ' | '.join([text] + p['notes']))
        for f in flags.get(r['index'], []):
            if f['kind'] != 'gap':
                print('  ! ' + flag_text(f))
    kinds = Counter(f['kind'] for f in tl['flags'])
    print(f'flow: {kinds["jump"]} jumps over {FLOW_JUMP_M:.0f} m across a line\'s start, {kinds["still"]} walk-ins whose body '
          f'stood over {STILL_S:.0f} s, {kinds["gap"]} gaps over {GAP_S:.0f} s with no spoken line')


# ---- a scene with no trail (the 3D cinema screen): what the log and the runner give ------------------------------------------

def read_runner(paths):
    """The runner's picks (conversation-walk.ps1's `reply (<policy>): card C, reply R (...)`): each {clock, policy, card, reply,
    file}, from each folder's steer.txt (else its console.txt), or the files named."""
    picks = []
    for path in paths or []:
        files = [path] if os.path.isfile(path) else [os.path.join(path, n) for n in ('steer.txt', 'console.txt')]
        for fn in files:
            if not os.path.isfile(fn):
                continue
            found = []
            with open(fn, encoding='utf-8-sig', errors='replace') as f:
                for line in f:
                    m = STEER_PICK.search(line)
                    if m:
                        folder = os.path.basename(os.path.dirname(os.path.abspath(fn)))
                        found.append({'clock': m.group('clock') or '', 'policy': m.group('policy'), 'card': int(m.group('card')),
                                      'reply': int(m.group('reply')), 'file': os.path.join(folder, os.path.basename(fn))})
            if found:
                picks.extend(found)
                break   # (one of the two is enough)
    return picks


def runner_start(paths):
    """The start the runner forced (conversation-walk.ps1 -StartAt: its reach.json's `startAt`), or None."""
    for path in paths or []:
        fn = os.path.join(path, 'reach.json') if os.path.isdir(path) else ''
        if os.path.isfile(fn):
            try:
                with open(fn, encoding='utf-8-sig') as f:
                    s = json.load(f).get('startAt')
            except (ValueError, OSError, AttributeError):
                continue
            if isinstance(s, int) and s >= 0:
                return s
    return None


def other_entry(g, entries, nxt):
    """Of a reply's entries (the first whose condition holds plays), the first from which the next pick's reply can be reached."""
    if nxt is not None and 'reply' in nxt:
        for x in entries:
            if 0 <= x < len(g.entries) and any(nxt['reply'] in g.entries[y]['replies'] for y in g.reachable(x)):
                return x
    return entries[0]


def walk_picks(g, start, picks, limit=300):
    """The lines a conversation plays from `start` with its wheels answered by `picks` in order ({reply} the runner's, or
    {position} the log's: the wheel's card, every card assumed offered): at each entry the next pick when it answers it, else its
    only reply. A reply with several entries plays the first whose condition holds: the walk follows the first that leads on to
    the next pick, and the step lists them all. Returns (steps, the picks left, why it stopped)."""
    steps, i, e, since, alts = [], 0, start, set(), None
    while True:
        if e is None or not 0 <= e < len(g.entries):
            return steps, picks[i:], f'E{e} is not in the graph'
        if len(steps) >= limit:
            return steps, picks[i:], f'{limit} lines'
        if e in since:
            return steps, picks[i:], f'a loop back to E{e} with no wheel answered'
        since.add(e)
        rs = g.entries[e]['replies']
        step = {'entry': e, 'speaker': g.speaker(e), 'wheel': g.wheel(e)}
        if alts:
            step['alternatives'] = alts
        steps.append(step)
        if not rs:
            return steps, picks[i:], 'the end'
        r = None
        if i < len(picks):
            p = picks[i]
            if 'reply' in p and p['reply'] in rs:
                r = p['reply']
            elif 'reply' not in p and len(rs) > 1 and p['position'] < len(rs):
                r = rs[p['position']]
            if r is not None:
                step['pick'] = dict(p)
                i += 1
                since = set()
        if r is None:
            if len(rs) == 1:
                r = rs[0]
            elif i < len(picks):
                p = picks[i]
                return steps, picks[i:], (f'the wheel at E{e} offers no R{p["reply"]} (the next pick)' if 'reply' in p else
                                          f'the wheel at E{e} has no card {p["position"]} (the next pick)')
            else:
                return steps, picks[i:], f'the wheel at E{e}, no pick left'
        step['reply'] = r
        es = [x for x in g.replies[r]['entries']]
        if not es:
            return steps, picks[i:], 'the end'
        alts = es if len(es) > 1 else None
        e = other_entry(g, es, picks[i] if i < len(picks) else None) if alts else es[0]


def best_walk(g, picks, start=None):
    """walk_picks from `start`, else from the start that uses the most picks (ties: the first start)."""
    best = None
    for s in ([start] if start is not None else (g.starts or [0])):
        steps, left, stop = walk_picks(g, s, picks)
        if best is None or len(left) < len(best[2]):
            best = (s, steps, left, stop)
    return best


def infer_plays(g, plays, runner, start=None):
    """Each play of the scene in the log (or, with none, the runner's alone): its log lines and the lines inferred from the
    runner's replies taken in its time (else the log's picks by the wheel's position), from `start` (the runner's -StartAt) or
    the start the picks fit."""
    out, windows = [], []
    for p in plays:
        b, e = day_seconds(p['begins']), day_seconds(p.get('ended') or p.get('ends'))
        windows.append([r for r in runner if b is not None and day_seconds(r['clock']) is not None
                        and b <= day_seconds(r['clock']) <= (e if e is not None else 1e9)])
    note = ''
    if runner and len(plays) == 1 and not windows[0]:
        windows, note = [list(runner)], "the runner's picks are outside the log's play (another run?): taken anyway"
    if not plays:
        plays, windows = [None], [list(runner)]
    for p, mine in zip(plays, windows):
        if mine:
            picks, source = [{'reply': r['reply'], 'card': r['card'], 'clock': r['clock']} for r in mine], 'runner'
        elif p and p['picks']:
            picks, source = [{'position': x['position'], 'location': x['location'], 'clock': x['clock']} for x in p['picks']], 'log'
        else:
            picks, source = [], 'none'
        forced = start
        start_, steps, left, stop = best_walk(g, picks, forced)
        play = {'source': source, 'note': note, 'runnerPicks': mine, 'start': start_,
                'starts': [] if forced is not None else list(g.starts), 'forcedStart': forced is not None, 'steps': steps,
                'picksLeft': left, 'stop': stop}
        if p:
            b, e = day_seconds(p['begins']), day_seconds(p.get('ended'))
            play.update({'n': p['n'], 'conversation': p['name'], 'begins': p['begins'], 'how': p.get('how', ''),
                         'noPlace': p.get('noPlace'), 'logPicks': p.get('picks', []), 'ended': p.get('ended'),
                         'endWhy': p.get('endWhy'), 'seconds': round(e - b, 1) if b is not None and e is not None else None})
        out.append(play)
    return out


def path_text(steps):
    out = []
    for s in steps:
        tok = '|'.join(f'E{x}' for x in s['alternatives']) if s.get('alternatives') else f'E{s["entry"]}'
        if s.get('alternatives') and s['alternatives'][0] != s['entry']:
            tok += f' (on through E{s["entry"]})'
        if 'pick' in s:
            k = s['pick']
            how = f', card {k["card"]}' if 'card' in k else f', position {k["position"]}' if 'position' in k else ''
            tok += f' [R{s["reply"]}{how}]'
        out.append(tok)
    return ' '.join(out)


def print_inferred(key, plays):
    print(f'{key}: inferred, no trail (a scene on the 3D cinema screen writes none): from the log and the runner')
    for p in plays:
        if 'n' in p:
            print(f'  conversation {p["n"]} ({p["conversation"]}) begins {p["begins"]}: {p["how"] or "?"}')
            if p['noPlace']:
                np_ = p['noPlace']
                why = np_['why'] if len(np_['why']) <= 160 else np_['why'][:157] + '...'
                print(f'    {np_["clock"]} no place for the player in this scene: {why}' + (f' -> {np_["then"]}' if np_['then'] else ''))
            for k in p['logPicks']:
                print(f'    {k["clock"]} the console\'s pick: position {k["position"]} at wheel location {k["location"]}')
            print(f'    {p["ended"]} ends' + (f' ({p["endWhy"]})' if p.get('endWhy') else '') +
                  (f', {p["seconds"]} s in' if p.get('seconds') is not None else '') if p.get('ended') else '    no end logged')
        else:
            print('  no play of it in the log (pass --log): the runner\'s picks alone')
        if p['runnerPicks']:
            files = sorted({r['file'] for r in p['runnerPicks']})
            print(f'  the runner\'s picks ({", ".join(files)}): ' +
                  ', '.join(f'R{r["reply"]} (card {r["card"]}, {r["policy"]})' for r in p['runnerPicks']))
        if p['note']:
            print(f'  ({p["note"]})')
        via = {'runner': "the runner's replies", 'log': "the console's picks by the wheel's position (every card assumed offered)",
               'none': 'no picks (up to the first wheel)'}[p['source']]
        starts = p.get('starts') or []
        print(f'  inferred from E{p["start"]}' + (' (the runner\'s -StartAt)' if p.get('forcedStart') else
                                                  f' (of {len(starts)} starts, the one the picks fit)' if len(starts) > 1 else '') +
              f' through {via}: {len(p["steps"])} lines; Ea|Eb: a reply\'s entries, the first whose condition holds plays')
        print('    ' + path_text(p['steps']) + f' ({p["stop"]})')
        if p['picksLeft']:
            print('    picks not used: ' + ', '.join(f'R{k["reply"]}' if 'reply' in k else f'position {k["position"]}'
                                                      for k in p['picksLeft']))


# ---- the commands ---------------------------------------------------------------------------------------------------------

def cmd_graph(a):
    r = find_conversation(a.scans, a.scene)
    if not r:
        sys.exit(f'no conversation {a.scene} in {a.scans}')
    g = Graph(r)
    print(f'{g.name}: {len(g.entries)} entries, {len(g.replies)} replies, starts {g.starts}, speakers {g.speakers}')
    for e, ent in enumerate(g.entries):
        mark = 'WHEEL' if g.wheel(e) else ''
        outs = ' '.join(f'R{x}->{g.replies[x]["entries"]}' for x in ent['replies']) or 'END'
        print(f'  E{e:<4} {g.speaker(e):<20} {mark:<5} {outs}')


def make_plan(g, key, start, targets):
    dist, rank = g.distances(set(targets)) if targets else ({}, {})
    ends = g.ends()
    lines, picks = simulate(g, start, rank, ends)
    reached = [t for t in targets if t in lines]
    return {'kind': 'mevr-scene-flow-plan', 'version': 1, 'scene': key, 'conversation': g.name, 'start': start,
            'targets': sorted(targets), 'rank': {str(r): d for r, d in rank.items() if d is not None},
            'ends': sorted(ends), 'lines': lines, 'picks': [{'entry': e, 'position': p, 'reply': r} for e, p, r in picks],
            'reached': reached, 'unreached': sorted(set(targets) - set(lines)),
            'otherStarts': [s for s in g.starts if s != start]}


def targets_of(row, event):
    out = []
    for e, evs in predicted_events(row).items():
        if any((ev['kind'] == 'walk-in' and ev['verdict'] == event) or (event == 're-stage' and ev['kind'] == 're-stage')
               for ev in evs):
            out.append(e)
    return sorted(out)


def cmd_plan(a):
    r = find_conversation(a.scans, a.scene)
    if not r:
        sys.exit(f'no conversation {a.scene} in {a.scans}')
    g = Graph(r)
    targets = [int(x.strip().lstrip('E')) for x in a.toward.split(',') if x.strip()] if a.toward else []
    if not targets and a.predicted:
        targets = targets_of(load_predicted(a.predicted, a.scene).get(a.scene), a.event)
    start = a.start if a.start is not None else (g.starts[0] if g.starts else 0)
    p = make_plan(g, a.scene, start, targets)
    print(f'{g.name}: start E{start} (other starts {p["otherStarts"]}); targets {["E%d" % t for t in targets]}')
    print(f'  the runner (-Picks cover) should play {len(p["lines"])} lines: ' + ' '.join(f'E{e}' for e in p['lines']))
    for k in p['picks']:
        print(f'    at E{k["entry"]}: reply R{k["reply"]} (card {k["position"]})')
    first, _ = simulate(g, start, policy='first')
    print(f'  first-card picks would play {len(first)} lines ({len(set(first))} distinct); cover: {len(set(p["lines"]))} distinct of '
          f'{len(g.reachable(start))} reachable from E{start}')
    if p['unreached']:
        for t in p['unreached']:
            via = [s for s in g.starts if t in g.reachable(s)]
            if start in via:
                print(f'  E{t} not reached by the plan: from E{start} only through a reply\'s later entry (the first entry whose '
                      f'condition holds plays; the plan takes each reply\'s first, so the game may still go there)')
            elif via:
                print(f'  E{t} not reached from E{start}: only from start(s) {via} (another start: the scene played again, or a '
                      f'condition on the start)')
            else:
                print(f'  E{t} not reached from any start')
    if a.out:
        with open(a.out, 'w', encoding='utf-8') as f:
            json.dump(p, f, indent=1)
        print(f'  plan written: {a.out}')


def cmd_targets(a):
    rows = load_predicted(a.predicted)
    keys = sorted(k for k, row in rows.items() if targets_of(row, a.event))
    print(f'{len(keys)} scenes with a predicted {a.event}')
    out = []
    for key in keys:
        r = find_conversation(a.scans, key)
        if not r:
            out.append((INF, key, 'not in the scans', []))
            continue
        g = Graph(r)
        ts = targets_of(rows[key], a.event)
        start = g.starts[0] if g.starts else 0
        p = make_plan(g, key, start, ts)
        firsts, _ = simulate(g, start, policy='first')
        out.append((len(p['unreached']), key, f'{len(p["reached"])}/{len(ts)} reached by cover from E{start} '
                    f'({sum(t in firsts for t in ts)} by first-card picks), {len(p["lines"])} lines', ts))
    for n, key, what, ts in sorted(out):
        print(f'  {key:<32} {what}; targets {["E%d" % t for t in ts]}')


def cmd_report(a):
    """Each trail of the scene against the graph, the predictions, the plan and the log; with no trail (the 3D cinema screen) or a
    --runner named, what the log and the runner give: the begin, the no-place, the picks, the end, the lines inferred."""
    r = find_conversation(a.scans, a.scene)
    if not r:
        sys.exit(f'no conversation {a.scene} in {a.scans}')
    g = Graph(r)
    pred = predicted_events(load_predicted(a.predicted, a.scene).get(a.scene)) if a.predicted else {}
    plan = json.load(open(a.plan, encoding='utf-8')) if a.plan else None
    paths = a.trail or trails_for(a.scene)[-(a.last or 3):]
    plays = read_log(a.log, a.scene)
    report = {'scene': a.scene, 'conversation': g.name, 'plays': []}
    for path in paths:
        t = read_trail(path, a.scene)
        if not t:
            continue
        logged = pair(t, plays)
        lines = t['lines']
        played = set(lines)
        picks, gaps = infer_picks(g, lines)
        start = lines[0] if lines else None
        reach = g.reachable(start) if start is not None else set()
        # A hub wheel shows at several entries with the same replies: count each reply once, at the wheels the run showed.
        shown = {r for e in played if g.wheel(e) for r in g.entries[e]['replies']}
        anywhere = {r for e in reach if g.wheel(e) for r in g.entries[e]['replies']}
        taken = {r for _, _, r, _ in picks}
        repeats = sum(c - 1 for c in Counter(lines).values() if c > 1)
        walkins = logged['walkins'] if logged else []
        events = judge_events(pred, played, walkins, t['people'], (logged or {}).get('restages', []))
        play = {'trail': os.path.basename(path), 'written': t['written'], 'mode': (logged or {}).get('mode'),
                'lines': lines, 'distinct': len(played), 'reachable': len(reach), 'repeats': repeats, 'gaps': gaps,
                'picks': [{'entry': e, 'position': p, 'reply': r} for e, p, r, _ in picks],
                'repliesTaken': len(taken & shown), 'repliesShown': len(shown), 'repliesReachable': len(anywhere),
                'neverTaken': sorted(f'R{r}' for r in shown - taken),
                'events': events, 'walkinsLogged': walkins, 'offMark': (logged or {}).get('offMark', [])}
        if plan:
            want = plan['lines']
            same = 0
            while same < min(len(want), len(lines)) and want[same] == lines[same]:
                same += 1
            play['planFollowed'] = same
            play['planDiverged'] = None if same >= min(len(want), len(lines)) else {'at': same, 'planned': want[same],
                                                                                      'played': lines[same]}
        report['plays'].append(play)
    for p in report['plays']:
        print(f'{a.scene} ({p["trail"]}, worldPoseWalkIn {p["mode"] or "?"}): {len(p["lines"])} lines shown, {p["distinct"]} '
              f'distinct of {p["reachable"]} reachable from E{p["lines"][0] if p["lines"] else "?"}; {p["repeats"]} repeated '
              f'(a loop); replies taken {p["repliesTaken"]} of the {p["repliesShown"]} its wheels offered '
              f'({p["repliesReachable"]} on the wheels reachable)')
        print('  lines: ' + ' '.join(f'E{e}' for e in p['lines']))
        if p['neverTaken']:
            print(f'  offered, never taken: {" ".join(p["neverTaken"][:20])}{" ..." if len(p["neverTaken"]) > 20 else ""}')
        if 'planFollowed' in p:
            d = p['planDiverged']
            print(f'  the plan: followed for {p["planFollowed"]} lines' + (f'; diverged at line {d["at"] + 1}: planned E{d["planned"]}, '
                                                                          f'played E{d["played"]}' if d else ''))
        for ev in p['events']:
            obs = ', '.join(ev.get('observed') or []) or '-'
            print(f'  E{ev["entry"]:<4} {ev["kind"]:<9} {str(ev["actor"]):<18} predicted {ev["verdict"]:<7} '
                  f'({ev.get("why") or ""}) -> {ev.get("judged", "")}{"; logged " + obs if ev["kind"] == "walk-in" else ""}')
        unpredicted = [w for w in p['walkinsLogged'] if w['entry'] not in pred]
        for w in unpredicted:
            print(f'  E{w["entry"]:<4} walk-in   {w["who"]:<18} not predicted -> {w["verdict"]}: {w["detail"][:110]}')
        for o in p['offMark']:
            print(f'  OFF ITS MARK: {o["who"]} {o["cm"]} cm')
    if not report['plays']:
        print(f'no scene trail of {a.scene} (pass --trail, or play it on a development build: the ring in '
              f'%LOCALAPPDATA%\\MEVR\\scene-trails)')
    # No trail (a scene on the 3D cinema screen writes none), or a runner named: what the log and the runner give.
    if a.runner or not report['plays']:
        runner = read_runner(a.runner)
        if plays or runner:
            report['inferred'] = infer_plays(g, plays, runner, runner_start(a.runner))
            print_inferred(a.scene, report['inferred'])
        else:
            print('  nothing to infer from: pass --log (its begin, end and picks) and --runner (the replies a conversation-walk took)')
    if a.json:
        with open(a.json, 'w', encoding='utf-8') as f:
            json.dump(report, f, indent=1)


def cmd_timeline(a):
    """One trail line by line: each entry shown, its start (seconds into the scene, the log's `at T s`), its length (to the next
    line or the trail's end) and speaker (--scans); under it each person's place at its start and end, the metres walked, the top
    speed, its pose jumps, root locks and facing decisions, and (--log) the walk-ins and re-stages the mod logged in it. Then the
    flow's problems: a jump over 1 m across a line's start, a walk-in whose body stood over 1 s (its legs on the spot), no spoken
    line for over 3 s. --json: the same as data (to stdout alone, or to a file)."""
    trail = load_trail_scene(a.trail)
    key = a.scene or trail['key']
    g = None
    if a.scans:
        r = find_conversation(a.scans, key)
        if r:
            g = Graph(r)
        else:
            print(f'(no conversation {key} in {a.scans}: no speakers)', file=sys.stderr)
    play = None
    if a.log:
        plays = read_log(a.log, key)
        play = pair({'written': trail['written']}, plays)
        if play is None:
            same = [p for p in plays if p['n'] == trail['serial']]
            play = same[0] if len(same) == 1 else None
        if play is None:
            print(f'(no play of {key} in {a.log} pairs with the trail: its end within 10 s of the writing, or conversation '
                  f'{trail["serial"]})', file=sys.stderr)
    tl = build_timeline(trail, g, play)
    if a.json == '-':
        json.dump(tl, sys.stdout, indent=1)
        print()
        return
    print_timeline(tl)
    if a.json:
        with open(a.json, 'w', encoding='utf-8') as f:
            json.dump(tl, f, indent=1)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('timeline', help=cmd_timeline.__doc__.split('\n')[0])
    s.add_argument('--trail', required=True, help='a scene trail (%%LOCALAPPDATA%%\\MEVR\\scene-trails\\<stamp>-<key>.json)')
    s.add_argument('--scans', help='the plain scans: the speakers, the wheels and non-text lines')
    s.add_argument('--scene', help="the conversation's key (default: the trail's)")
    s.add_argument('--log', help="the mod's log of the run (LE2MEVR.log): the walk-ins and re-stages per line")
    s.add_argument('--json', nargs='?', const='-', help='the same as data: to stdout alone, or to the file named')
    for name in ('graph', 'plan', 'report', 'targets'):
        s = sub.add_parser(name)
        s.add_argument('--scans', required=True, help='the plain scans: a folder of *.jsonl or one file')
        if name != 'targets':
            s.add_argument('--scene', required=True)
        if name in ('plan', 'report', 'targets'):
            s.add_argument('--predicted', required=(name == 'targets'), help="stage-once-plan.py's plan.jsonl")
        if name in ('plan', 'targets'):
            s.add_argument('--event', default='carry', help='carry | stand | re-stage: the predicted lines to reach')
        if name == 'plan':
            s.add_argument('--toward', help='entries to reach, E5,E7 (instead of --event)')
            s.add_argument('--start', type=int)
            s.add_argument('--out')
        if name == 'report':
            s.add_argument('--trail', nargs='*')
            s.add_argument('--last', type=int, help='the newest N trails of the scene in the ring (default 3)')
            s.add_argument('--log')
            s.add_argument('--plan')
            s.add_argument('--runner', nargs='*', help="a conversation-walk folder (its steer.txt's `reply (cover): card C, reply R`): "
                           "with no trail, the lines inferred from its replies")
            s.add_argument('--json')
    a = ap.parse_args(argv)
    {'graph': cmd_graph, 'plan': cmd_plan, 'report': cmd_report, 'targets': cmd_targets, 'timeline': cmd_timeline}[a.cmd](a)


if __name__ == '__main__':
    main(sys.argv[1:])
