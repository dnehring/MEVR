# SPDX-License-Identifier: MIT
"""Suggest recording routes. No game requests, save access or changes to the corpus."""
import argparse
import collections
import datetime
import json
from pathlib import Path
import re


def require(node, value, flags):
    """Return a new conjunction, False for impossible or None for unknown."""
    index, arg = node.get('conditional'), node.get('conditionalParam')
    if index == -1:
        return flags if value else False
    if (type(index) is not int or index < 0 or node.get('fireConditional') is not False
            or type(arg) is not int or arg not in (0, 1)):
        return None
    expected = arg if value else 1 - arg
    if flags.get(index, expected) != expected:
        return False
    return {**flags, index: expected}


def ordered(nodes, indices, flags, blocked):
    for i in indices:
        if type(i) is not int or not 0 <= i < len(nodes):
            blocked.add('invalid-entry')
            return
        yes = require(nodes[i], True, flags)
        if yes is None:
            blocked.add('unknown-ordered-gate')
            return
        if yes is not False:
            yield i, yes
        flags = require(nodes[i], False, flags)
        if flags is False:
            return


def read_walk(opening, log, row, key):
    """Join one successful reach log to a recorded opening, never by scene key alone."""
    record = json.loads(opening.read_bytes())
    lines = log.read_text(encoding='utf-8-sig').splitlines()
    results = [json.loads(s[8:]) for s in lines if s.startswith('result: ')]
    if len(results) != 1:
        raise ValueError('Expected a single reach result')
    result = results[0]
    stamp = datetime.datetime.strptime(opening.name[:19], '%Y-%m-%d_%H-%M-%S').isoformat()
    if (result['id'] != row['game'] + ':' + key or result['outcome'] != 'started'
            or result.get('world') is not True or not result['since'] <= stamp <= result['when']
            or record['game'] != row['game'] or record['tag'] != 'opening'
            or record['conversation'].removeprefix('BioConversation ').casefold() != row['conversation'].casefold()
            or not any(p['source'] == opening.name for p in row['plays'])):
        raise ValueError('Walk does not match a recorded first-person opening')
    wheels = []
    navigation = False
    for line in lines:
        if 'menu probe R' in line:
            navigation = True
        match = re.search(r'reply \(\w+\): card (\d+), reply (\d+) .*?the cards: ([\d:R ]+)\)', line)
        if match:
            cards = dict(re.findall(r'(\d+):R(\d+)', match[3]))
            if cards.get(match[1]) != match[2]:
                raise ValueError('Chosen card missing from wheel')
            wheels.append((int(match[2]), set(map(int, cards.values())), navigation))
            navigation = False
    if not wheels:
        raise ValueError('No recorded picks')
    return record['entry'], wheels


def priority(route):
    return (['observed-cards', 'graph', 'check-menu'].index(route['tier']),
            -len(route['gain']), len(route['picks']), len(route['assumedBools']), route['picks'])


def plan(conv, missing, walks=()):
    nodes, replies = conv['nodes'], conv['replyNodes']
    blocked, suggestions, reached = set(), [], set()
    openings = {}
    queue = collections.deque()
    for opening, flags in ordered(nodes, conv['starting'], {}, blocked):
        openings[opening] = flags
        queue.append((opening, flags, (), (), (), False))
    seen = set()
    while queue:
        entry, flags, path, picks, evidence, mutable = queue.popleft()
        if entry in path:
            blocked.add('loop')
            continue
        path = path + (entry,)
        relevant = [w for start, w in walks if start == path[0] and len(w) > len(picks)
                    and tuple(wheel[0] for wheel in w[:len(picks)]) == picks]
        # Preserve observed prefixes when a shorter, untested path rejoins the same line.
        state = (path[0], entry, tuple(sorted(flags.items())), picks if relevant else None,
                 frozenset(evidence), mutable)
        if state in seen:
            continue
        seen.add(state)
        if len(seen) > 4096:
            blocked.add('search-limit')
            break
        node = nodes[entry]
        if entry in missing and not node.get('ambient'):
            reached.add(entry)
            tier = ('check-menu' if any(x in ('submenu', 'unseen-card') for x in evidence)
                    else 'observed-cards' if evidence and all(x == 'offered' for x in evidence)
                    and flags == openings[path[0]]
                    else 'graph')
            suggestions.append(dict(opening=path[0], assumedBools=flags, entries=path, picks=picks,
                                    target=entry, gain=sorted(missing.intersection(path)), evidence=evidence,
                                    tier=tier, possibleStateChange=mutable))
        links = node['replies']
        categories = {e['index']: e.get('category') for e in node.get('replyEdges', [])}
        if any(type(i) is not int or not 0 <= i < len(replies) for i in links):
            blocked.add('invalid-reply')
            continue
        auto = len(links) == 1 and replies[links[0]]['type'] == 'REPLY_AUTOCONTINUE'
        if not auto and any(not w[len(picks)][1].issubset(links) for w in relevant):
            blocked.add('wheel-mismatch')
            continue
        for i in links:
            reply = replies[i]
            gate = require(reply, True, flags)
            if gate is None:
                blocked.add('unknown-reply-gate')
                continue
            if gate is False:
                continue
            next_picks, proof = picks, evidence
            if not auto:
                # A submenu observation never promotes a topic to a main-wheel card.
                observed = [w[len(picks)] for w in relevant if i in w[len(picks)][1]]
                if any(len(w) < 3 or not w[2] for w in observed):
                    label = 'offered'
                elif observed or categories.get(i) == 'REPLY_CATEGORY_INVESTIGATE':
                    label = 'submenu'
                else:
                    label = 'unseen-card' if relevant else 'graph'
                next_picks, proof = picks + (i,), evidence + (label,)
            changed = mutable or any(n.get(k, -1) != -1 for n in (node, reply) for k in ('transition', 'script'))
            for dest, constraints in ordered(nodes, reply['entries'], gate, blocked):
                queue.append((dest, constraints, path, next_picks, proof, changed))
    suggestions.sort(key=priority)
    return dict(routes=suggestions, unresolved=sorted(missing-reached), limits=sorted(blocked))


def run(argv, reach):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game', choices=reach.GAMES, required=True)
    parser.add_argument('--scene', help='exact ledger key, default all matched conversations')
    parser.add_argument('--corpus', required=True, type=Path)
    parser.add_argument('--scans', nargs='+')
    parser.add_argument('--walk', type=Path, nargs=2, action='append', metavar=('OPENING', 'LOG'))
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--probe-menu', action='store_true', help='LE2 development only, probe the first topic')
    args = parser.parse_args(argv)
    if args.probe_menu and (args.game != 'LE2' or not args.scene or not args.walk):
        parser.error('--probe-menu needs LE2, one scene and recorded wheel evidence')
    if args.walk and not args.scene:
        parser.error('--walk requires one --scene')
    ledger = reach._load('scene_ledger', 'scene-ledger.py')
    paths = ledger.scan_files(args.scans or [reach.SD.scans(args.game)])
    if not paths:
        parser.error('No scan files')
    census = ledger.sequel_census(args.game, paths, {})
    matches = collections.defaultdict(list)
    for key, data in census.items():
        conv = data['conv']
        if conv.get('game') == args.game:
            matches[conv['name'].casefold()].append((key, data))
    reports = []
    walks = []
    for row in json.loads(args.corpus.read_bytes())['rows']:
        if row['game'] != args.game:
            continue
        choices = matches[row['conversation'].casefold()]
        if args.scene and not any(k == args.scene for k, _ in choices):
            continue
        report = dict(conversation=row['conversation'], status='unmatched')
        reports.append(report)
        if len(choices) != 1:
            continue
        key, data = choices[0]
        conv = data['conv']
        report['key'] = key
        if reach.ROMANCE.search(key) or any(reach.ROMANCE.search(s['package']) for s in data['starts']):
            report['status'] = 'refused'
        elif not data['starts']:
            report['status'] = 'no-start'
        elif len(conv['nodes']) != row['entries']:
            report['status'] = 'graph-mismatch'
        else:
            walks = [read_walk(o, log, row, key) for o, log in args.walk or []]
            report.update(status='hypothesis', **plan(conv, set(row['coverage']['missing']), walks))
    if not reports or (args.scene and len(reports) != 1):
        parser.error('Expected matching coverage and scan')
    # Alternative paths overlap, so never sum their gains.
    shortlist = [dict(key=s['key'], **s['routes'][0]) for s in reports if s.get('routes')]
    shortlist.sort(key=priority)
    result = dict(game=args.game, shortlist=shortlist, scenes=reports)
    args.out.mkdir(parents=True, exist_ok=False)
    (args.out/'branches.json').write_text(json.dumps(result, indent=2), encoding='utf8')
    for report in reports:
        best = next((s for s in report.get('routes', []) if s['tier'] == 'observed-cards'), None)
        if args.probe_menu:
            best = next((s for s in report.get('routes', []) if s['evidence'][:1] == ('submenu',)
                         and any(start == s['opening'] for start, _ in walks)), None)
        if best and len(set(best['picks'])) == len(best['picks']):
            key = report['key']
            if not re.fullmatch('[a-zA-Z0-9_]+', key):
                continue
            flow = dict(target=best, rank={r: i for i, r in enumerate(best['picks'])}, ends=[])
            if args.probe_menu:
                flow['probeTopic'] = best['picks'][0]
            (args.out/(key+'.json')).write_text(json.dumps(flow, indent=2), encoding='utf8')
    print(dict(collections.Counter(s['status'] for s in reports)))
    return 0
