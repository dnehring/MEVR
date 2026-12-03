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
                                        [--plan <plan.json>] [--json <out>]

The runner's picks (`-Picks cover`, with or without a plan): at each wheel the card whose reply this run took the fewest times,
ties to the plan's rank (the fewest lines to a target line), then the wheel's order; once every card of a wheel was taken, a reply
that ends the conversation. `choose()` here is the same rule, so `plan` prints the lines the runner should play and `report` shows
where the game went another way (a condition, a reply the wheel didn't offer).

Game data stays out of the repository: the scans, the plans and the reports are written under scratch\\ (or the session folder).
"""
import argparse
import glob
import json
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
            self.entries.append({'speaker': e.get('speaker'), 'replies': replies, 'cond': e.get('conditional', -1)})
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
BEGINS = re.compile(r'\[(?P<clock>[\d:.]+)\] \[\w+\] conversation world: conversation (?P<n>\d+) \((?P<name>[^)]*)\) begins')
ENDS = re.compile(r'\[(?P<clock>[\d:.]+)\] \[\w+\] conversation world: walk-ins: conversation (?P<n>\d+): worldPoseWalkIn (?P<mode>\w+)')


def observed_verdict(detail):
    d = detail
    for pat, v in (('carried to its mark', 'carry'), ('arrived after', 'arrived'), ('cut short', 'cut short'),
                   ('played as the game made it', 'as made'), ('it stands until the walk arrives', 'stand'),
                   ('played on the spot', 'on the spot'), ('held still', 'hold')):
        if pat in d:
            return v
    return 'other'


def read_log(path, key):
    """The log's conversations of this scene: each {n, begins, ends, mode, walkins: [...]}."""
    plays, open_ = [], {}
    if not path or not os.path.exists(path):
        return plays
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = BEGINS.search(line)
            if m:
                if key.lower() in m.group('name').lower():
                    open_[m.group('n')] = {'n': int(m.group('n')), 'name': m.group('name'), 'begins': m.group('clock'),
                                           'walkins': [], 'offMark': [], 'restages': []}
                    plays.append(open_[m.group('n')])
                continue
            if not open_:
                continue
            m = WALKIN.search(line)
            if m:
                for p in open_.values():
                    p['walkins'].append({'who': m.group('who'), 'at': float(m.group('t')), 'entry': int(m.group('entry')),
                                         'verdict': observed_verdict(m.group('detail')), 'detail': m.group('detail')})
                continue
            m = OFFMARK.search(line)
            if m:
                for p in open_.values():
                    p['offMark'].append({'who': m.group('who'), 'cm': int(m.group('cm'))})
                continue
            m = RESTAGE.search(line)
            if m:
                for p in open_.values():
                    p['restages'].append({'who': m.group('who'), 'entry': int(m.group('entry')), 'detail': m.group('detail')})
                continue
            m = ENDS.search(line)
            if m and m.group('n') in open_:
                p = open_.pop(m.group('n'))
                p['ends'] = m.group('clock')
                p['mode'] = m.group('mode')
    return plays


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


def infer_picks(g, lines):
    """The replies taken between the lines as shown: for each consecutive pair a -> b, the reply of a whose entries lead to b
    (straight, or through lines not shown: Shepard's, non-text)."""
    picks, gaps = [], 0
    for a, b in zip(lines, lines[1:]):
        found = None
        for pos, r in enumerate(g.entries[a]['replies']):
            todo, seen = deque((x, 0) for x in g.replies[r]['entries']), set()
            while todo:
                e, depth = todo.popleft()
                if e == b:
                    found = (a, pos, r, depth)
                    break
                if e in seen or depth > 3 or not 0 <= e < len(g.entries) or g.wheel(e):
                    continue
                seen.add(e)
                for r2 in g.entries[e]['replies']:
                    todo.extend((x, depth + 1) for x in g.replies[r2]['entries'])
            if found:
                break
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
    if a.json:
        with open(a.json, 'w', encoding='utf-8') as f:
            json.dump(report, f, indent=1)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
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
            s.add_argument('--json')
    a = ap.parse_args(argv)
    {'graph': cmd_graph, 'plan': cmd_plan, 'report': cmd_report, 'targets': cmd_targets}[a.cmd](a)


if __name__ == '__main__':
    main(sys.argv[1:])
