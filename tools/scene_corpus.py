# SPDX-License-Identifier: MIT
"""Private character coverage from pose exports, start bindings and whole recorded plays."""
import argparse
from collections import Counter, defaultdict
import html
import json
import math
import os
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scene_audit as audit
import scene_director as director
import scene_marks as marks
import scene_position as position
import scene_view as view


def canonical(name):
    return name.removeprefix('BioConversation ').casefold()


def actor_match(p, names):
    # Match complete aliases only. A relative, prop or other pawn can share a prefix.
    label = (p.get('name') or '').casefold()
    pawn = re.sub(r'_\d+$', '', (p.get('id') or '').casefold())
    return label in names or pawn in names


def owner_speaking(st, row):
    """Corroborate a scene-local owner without turning a reused object ID into a cast alias."""
    if st.get('entry') not in row.get('ownerEntries', []):
        return False
    actors = [p for p in st['people'] if p.get('owner')]
    if len(actors) != 1:
        return False
    p = actors[0]
    start = p.get('start')
    return (p.get('role') == 'speaker' and not p.get('hidden') and not audit.lying(p)
            and p.get('id') == row['ownerId'] and bool(start)
            and math.dist(start, row['ownerAt']) <= 1.0)


def observed(play, names, row=None):
    counts, ranges, frames = Counter(), [], Counter()
    entries = set()
    speaking = set()
    owner_entries = set()
    for st in play:
        matches = [p for p in st['people'] if actor_match(p, names)]
        if not matches:
            counts['noAlias'] += 1
            if row and owner_speaking(st, row):
                owner_entries.add(st['entry'])
            continue
        if len(matches) != 1:
            counts['ambiguous'] += 1
            if any(p.get('hidden') and p.get('role') == 'speaker' for p in matches):
                counts['hiddenSpeaker'] += 1
            continue
        actor = matches[0]
        if actor.get('hidden') or audit.lying(actor):
            counts['hiddenOrProne'] += 1
            continue
        role = actor.get('role') or 'unknown'
        counts[role] += 1
        if role in ('speaker', 'listener') and st.get('entry') is not None:
            entries.add(st['entry'])
            if role == 'speaker':
                speaking.add(st['entry'])
        projected = view.frame(st, actor, 90)
        frames[projected['state']] += 1
        if projected.get('distanceM') is not None:
            ranges.append(projected['distanceM'])
    return dict(source=play[0]['_file'], samples=len(play), counts=counts, framing=frames,
                entries=sorted(entries), speaking=sorted(speaking), ownerOnly=sorted(owner_entries),
                nearestM=min(ranges, default=None))


def coverage(row):
    """Count distinct matching entry indices once across all plays of this conversation."""
    authored = set(row.get('speakers', []))
    recorded = {e for play in row['plays'] for e in play['speaking']}
    return dict(covered=sorted(recorded & authored), missing=sorted(authored - recorded),
                unmatched=sorted(recorded - authored))


def inventory(game, poses, scans, tags, voice, tokens, compare=None):
    owners = defaultdict(set)
    starts = defaultdict(set)
    if not scans.is_dir() or not any(scans.glob('*.jsonl')):
        raise ValueError('Missing start bindings directory')
    for f in sorted(scans.glob('*.jsonl')):
        for r in director.records(f, ['start']):
            if r.get('game') == game and r.get('conv'):
                owners[canonical(r['conv'])].add((r.get('ownerTag') or '').casefold())
                starts[canonical(r['conv'])].add(((r.get('owner') or '').split('.')[-1],
                                                  tuple(r.get('ownerAt') or [])))
    convs, tracks, clips, summary = {}, defaultdict(list), {}, None
    for r in director.records(poses, ['conversation', 'line', 'anim', 'summary']):
        if r.get('game') != game:
            continue
        if r['kind'] == 'conversation':
            key = canonical(r['name'])
            if key in convs:
                raise ValueError('Ambiguous conversation export')
            convs[key] = r
        elif r['kind'] == 'line':
            tracks[canonical(r['conversation']), r['node']].append(r)
        elif r['kind'] == 'anim':
            director.index_clip(clips, r)
        else:
            summary = {k: r.get(k) for k in ('read', 'failed', 'missingCount', 'conversations')}
    if not convs or not summary or summary['conversations'] != len(convs):
        raise ValueError('Incomplete or mismatched pose export')
    rows = {}
    if compare is not None:
        # An empty camera map omits shot coordinates only. Player mark and cue joins
        # use line keys and recorded transforms, as in the individual optimizer.
        for key in compare:
            if key in convs:
                lines = defaultdict(list)
                for entry in convs[key]['entries'] + convs[key].get('replies', []):
                    node = entry.get('exportId')
                    if node:
                        lines[node] = tracks[key, node]
                compare[key] = director.bind_entries(convs[key], lines, {}, clips)
    for key, c in convs.items():
        slots = {i for i, t in enumerate(c['speakers']) if t.casefold() in tags}
        if owners[key] and owners[key] <= tags:
            slots.add(-1)
        remote = {i for i, t in enumerate(c['speakers']) if t.casefold() in voice}
        hint = bool(set(re.split('[^a-z0-9]+', key)) & tokens)
        if not (slots or remote or hint or owners[key] & tags):
            continue
        entries = c['entries']
        spoken = [i for i, e in enumerate(entries) if e.get('speaker') in slots]
        heard = [i for i, e in enumerate(entries) if e.get('listener') in slots]
        radio = [i for i, e in enumerate(entries) if e.get('speaker') in remote]
        category = ('speaker' if spoken else 'listener' if heard else 'voice' if radio else
                    'binding' if slots or owners[key] & tags else 'nameOnly')
        facts, repeated, timed = Counter(), [], []
        def track(entry):
            node = entry.get('exportId')
            matches = tracks[key, node]
            return director.describe(matches[0], {}, clips) if node and len(matches) == 1 else None

        for i in sorted(set(spoken + heard)):
            line = track(entries[i])
            if not line:
                facts['unresolved'] += 1
                continue
            kind, signature = marks.mark(line)
            facts[kind] += 1
            if kind == 'timed_or_multiple':
                timed.append(i)
            if kind == 'initial':
                for j in entries[i].get('replies', []):
                    if 0 <= j < len(c['replies']):
                        reply = track(c['replies'][j])
                        if reply and marks.mark(reply) == (kind, signature):
                            repeated.append(dict(entry=i, reply=j))
            if 'paired_animation' in line['cues']:
                facts['paired'] += 1
            if 'shot_change' in line['cues']:
                facts['multiShot'] += 1
        rows[key] = dict(game=game, conversation=key, evidence=category, speakers=spoken,
                         listeners=heard, voice=radio, owner=-1 in slots, entries=len(entries),
                         trackFacts=facts, repeatedEdges=repeated, timedEntries=timed, plays=[])
        if owners[key] == {''} and len(starts[key]) == 1:
            actor, at = next(iter(starts[key]))
            if actor and len(at) == 3:
                rows[key].update(ownerId=actor, ownerAt=at,
                                 ownerEntries=[i for i, e in enumerate(entries) if e.get('speaker') == -1])
    return rows, summary


def recurring(comparisons):
    """Group by scene, actor and entry transition, never by elapsed time or display name."""
    groups = defaultdict(dict)
    fields = ('actor', 'previousEntry', 'entry', 'role', 'kind', 'timing')
    for play in comparisons:
        for event in play.get('continuity', []):
            if not event['comparable']:
                continue
            key = (play['game'], play['conversation'], *(event[k] for k in fields))
            groups[key].setdefault(play['source'], []).append(event)
    result = []
    for (game, conversation, *values), sources in groups.items():
        if len(sources) < 2:
            continue
        events = [e for group in sources.values() for e in group]
        common = set.intersection(*(set(e['cues']) for e in events))
        result.append(dict(game=game, conversation=conversation, **dict(zip(fields, values)),
                           plays=len(sources), commonCues=sorted(common),
                           samples={src: [e['index'] for e in group] for src, group in sources.items()}))
    return result


def build(sources, stances, tags, voice, tokens, names, compare_all=False):
    tables, summaries, bindings = {}, {}, {}
    games = {s[0] for s in sources}
    records = []
    for f in sorted(stances.glob('*.json')):
        r = json.loads(f.read_bytes())
        game = r.get('game', 'LE1')
        if game in games and r.get('conversation') and r.get('opening') != 'moment':
            records.append(dict(r, _file=f.name))
            if compare_all:
                bindings.setdefault(game, {})[canonical(r['conversation'])] = {}
    for game, poses, scans in sources:
        if game in tables:
            raise ValueError('Duplicate game source')
        tables[game], summaries[game] = inventory(game, Path(poses), Path(scans), tags, voice, tokens,
                                                  bindings.get(game))
    comparisons = []
    for play in audit.group(records).values():
        game = play[0].get('game', 'LE1')
        key = canonical(play[-1]['conversation'])
        rows = tables[game]
        if compare_all:
            lines = bindings[game][key]
            check = dict(game=game, conversation=key, source=play[0]['_file'], samples=len(play), joined=bool(lines))
            if lines:
                report = view.evaluate(play, lines)
                check['continuity'] = report['continuity']
                opt = position.optimize(play, lines, report)
                check.update({k: opt[k] for k in ('outcome', 'marks', 'tested', 'eligible', 'best', 'blocked')})
            comparisons.append(check)
        if key not in rows and not any(actor_match(p, names) for st in play for p in st['people']):
            continue
        row = rows.setdefault(key, dict(game=game, conversation=key, evidence='recordOnly', plays=[]))
        row['plays'].append(observed(play, names, row))
    result = [r for rows in tables.values() for r in rows.values()]
    for row in result:
        row['counts'] = sum((p['counts'] for p in row['plays']), Counter())
        row['framing'] = sum((p['framing'] for p in row['plays']), Counter())
        row['activeEntries'] = sorted({e for p in row['plays'] for e in p['entries']})
        row['coverage'] = coverage(row)
        row['ownerOnly'] = sorted({e for p in row['plays'] for e in p['ownerOnly']})
    return dict(scans=summaries, comparisons=comparisons, recurring=recurring(comparisons), rows=sorted(result, key=lambda r: (
        -len(r['plays']), -len(r.get('speakers', [])), r['game'], r['conversation'])))


def render(report):
    rows = []
    summary = []
    flags = defaultdict(list)
    for event in report.get('recurring', []):
        flags[event['game'], event['conversation']].append(event)
    for game in report['scans']:
        scenes = [r for r in report['rows'] if r['game'] == game]
        if not scenes:
            continue
        speaker_count = sum(bool(r.get('speakers')) for r in scenes)
        samples = sum(r['counts'].get('speaker', 0) for r in scenes)
        captures = sum(r['counts'].get('speaker', 0) > 0 for r in scenes)
        covered = sum(len(r['coverage']['covered']) for r in scenes)
        total = sum(len(r.get('speakers', [])) for r in scenes)
        summary.append(f'<article><b>{html.escape(game)} · {len(scenes)} leads</b><br>{speaker_count} conversations with a speaking role'
                       f'<br>{samples:,} recorded speaker samples in {captures} conversations'
                       f'<br>{covered:,} of {total:,} distinct speaking entries matched</article>')
    comparisons = report['comparisons']
    if comparisons:
        tested = sum(bool(r.get('tested')) for r in comparisons)
        candidates = sum(bool(r.get('best')) for r in comparisons)
        summary.append(f'<article><b>Trilogy controls · {len(comparisons):,} plays</b><br>{tested} plays with offsets tested'
                       f'<br>{candidates} leads for offline review</article>')
    for r in report['rows']:
        c, t = r['counts'], r.get('trackFacts', {})
        columns = [r['game'], r['conversation'].split('.')[-1], r['evidence'], len(r.get('speakers', [])),
                   len(r.get('listeners', [])), t.get('initial', 0), t.get('timed_or_multiple', 0),
                   len(r.get('repeatedEdges', [])), t.get('paired', 0), len(r['plays']), c.get('speaker', 0),
                   c.get('listener', 0), c.get('ambiguous', 0), len(r['coverage']['covered']), len(r['ownerOnly'])]
        cells = [html.escape(str(x)) for x in columns]
        facts = dict(speakerEntries=r.get('speakers', []), listenerEntries=r.get('listeners', []),
                     recurringContinuity=flags[r['game'], r['conversation']],
                     voiceEntries=r.get('voice', []), matchingReplies=r.get('repeatedEdges', []),
                     timedOrMultiple=r.get('timedEntries', []), observedEntries=r['activeEntries'],
                     speakingCoverage=r['coverage'], ownerOnlyEntries=r['ownerOnly'],
                     sampleCounts=c, projectedHeads=r['framing'])
        cells[1] = ('<details><summary>'+cells[1]+'</summary><pre>'+
                    html.escape(json.dumps(facts, indent=2))+'</pre></details>')
        rows.append('<tr>'+''.join('<td>'+x+'</td>' for x in cells)+'</tr>')
    return """<!doctype html><meta charset="utf-8"><title>Dialogue corpus</title>
<style>body{background:#101922;color:#e3edf4;font:15px system-ui;margin:2rem}
table{border-collapse:collapse;width:100%;font-size:14px}th,td{padding:.45rem;text-align:right;border-bottom:1px solid #364959}
section{display:flex;flex-wrap:wrap;gap:1rem}article{background:#192f40;padding:1rem;line-height:1.6;flex:auto}
b,summary{color:#68e4d3}summary{cursor:pointer}p{max-width:95ch;line-height:1.5;color:#bdcfdd}
pre{max-height:19rem;overflow:auto;font-size:12px}input{margin-bottom:1rem}
th{background:#20374a;position:sticky;top:0}td:nth-child(2),td:nth-child(3){text-align:left}h1{color:#68e4d3}
tr:hover{background:#20374a}input{padding:.5rem;width:20rem}</style>
<h1>Character dialogue corpus · """ + html.escape(report['filters']['aliases'][0].capitalize()) + """</h1>
<section>""" + ''.join(summary) + """</section>
<p>Speaker and listener entries are authored possibilities. Zero-time and timed keys describe player placements on those entries.
Matching replies repeat an entry's zero-time key on a possible branch. Paired actions can overlap either category.
A name or binding alone does not confirm a role.</p>
<p>Recorded samples count unambiguous roles. Duplicate actors stay separate. A role says nothing about line of sight.
Matched entries require the same speaking role in the recording and script. Each counts once per conversation.
Owner-only entries match an unnamed scene owner by object and starting position. They give no character credit.
Recurring continuity flags in the details require the same object and entry transition in at least two plays.
Shared cues describe the track and do not dismiss an audit finding.
Expand a conversation for missing and unmatched indices. Sample counts include repeated plays.</p>
<input type="search" aria-label="Filter rows" placeholder="Filter by game, conversation or evidence"
oninput="for(const r of document.querySelectorAll('tbody tr'))r.hidden=![r.cells[0],r.querySelector('summary'),r.cells[2]].some(c=>c.textContent.toLowerCase().includes(this.value.toLowerCase()))">
<table><thead><tr>""" + ''.join('<th>'+x+'</th>' for x in ['Game', 'Conversation', 'Evidence', 'Speaker entries',
        'Listener entries', 'Zero-time', 'Timed or multiple', 'Matching replies', 'Paired', 'Plays', 'Speaker samples',
        'Listener samples', 'Ambiguous samples', 'Matched entries', 'Owner only']) + '</tr></thead><tbody>'+''.join(rows)+'</tbody></table>'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', action='append', nargs=3, metavar=('GAME', 'POSES', 'SCANS'), required=True)
    parser.add_argument('--stances', type=Path, default=Path(os.environ['LOCALAPPDATA'])/'MEVR/stances')
    for field in ('tag', 'voice', 'token', 'alias'):
        parser.add_argument('--'+field, action='append', default=[], type=str.casefold)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--compare-all', action='store_true', help='Also replay all recorded non-moment conversations')
    a = parser.parse_args()
    if not a.tag or not a.alias or not a.stances.is_dir():
        parser.error('Supply an actor tag, a recorded alias and a valid stances directory')
    if a.out.exists():
        parser.error('Use a new private output directory')
    result = build(a.source, a.stances, set(a.tag), set(a.voice), set(a.token), set(a.alias), a.compare_all)
    result['filters'] = dict(tags=a.tag, voice=a.voice, tokens=a.token, aliases=a.alias)
    a.out.mkdir(parents=True, exist_ok=False)
    (a.out/'corpus.json').write_text(json.dumps(result, indent=2, allow_nan=False), encoding='utf8')
    (a.out/'corpus.html').write_text(render(result), encoding='utf8')
    print(len(result['rows']), 'conversations', sum(len(r['plays']) for r in result['rows']), 'plays')


if __name__ == '__main__':
    main()
