# SPDX-License-Identifier: MIT
"""Tests for the scene ledger (research/98, lane SCN1): tools/scene-predict (mevr-scene-predict, the mod's own conversation rules from
core/vr/ConversationWorld over a scene described offline) on synthetic scenes, and tools/scene-ledger.py's census-to-input rule, its
predicted findings, its calibration tallies and its diff on synthetic rows. Made-up places and names; no game data.

    python -I tests/ScenePredictTests.py <mevr-scene-predict.exe>   (ctest mevr-scene-predict)
"""
import importlib.util
import io
import json
import os
import re
import runpy
import subprocess
import sys
import tempfile
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_ledger', os.path.join(HERE, '..', 'tools', 'scene-ledger.py'))
ledger = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ledger)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


def predict(exe, scenes):
    folder = tempfile.mkdtemp(prefix='mevr-scene-predict-')
    src, dst = os.path.join(folder, 'in.jsonl'), os.path.join(folder, 'out.jsonl')
    with open(src, 'w', encoding='utf-8') as f:
        for s in scenes:
            f.write(json.dumps(s) + '\n')
    r = subprocess.run([os.path.abspath(exe), src, dst], capture_output=True, text=True)
    check(r.returncode == 0, f'the predictor ran ({r.stdout.strip()} {r.stderr.strip()})')
    return {p['id']: p for p in (json.loads(t) for t in open(dst, encoding='utf-8'))}


def rules(p):
    return sorted({f['rule'] for f in p.get('findings', [])})


def scene(id, start, mark=None, owner=None, people=(), **more):
    s = {'id': id, 'start': start, 'mark': mark, 'owner': owner, 'people': list(people), 'squad': 0, 'doors': [], 'sightToMark': True,
         'startPlace': 'scene'}
    s.update(more)
    return s


def test_predictor(exe):
    owner = {'id': 0, 'at': [300, 0, 0]}
    candidates = [dict(scene('range', [0, 0, 0], owner=owner), squad=2), scene('alone', [0, 0, 0], owner=owner)]
    with tempfile.TemporaryDirectory() as tmp:
        results = predict(exe, candidates)
        # A synthetic finding unique to the original two-slot forecast must survive the comparison.
        results['range']['findings'].append(dict(rule='only-at-two'))
        rows = ledger.squad_range(candidates, results, exe, tmp)
        check(len(rows) == 1 and len(rows[0]['byCount']) == 3 and 'only-at-two' in rows[0]['conditional']
              and 'only-at-two' not in rows[0]['common'] and candidates[0]['squad'] == 2,
              'squad sensitivity includes zero and preserves original forecast')
    out = predict(exe, [
        # The mark a step away: stay; the owner 3 m off, nobody else: nothing to find.
        scene('stay', [0, 0, 0], mark=[50, 0, 0], owner=owner),
        # The mark across the room, in sight: a walk-in, the player's place the mark (worldStartPlace = scene).
        scene('walkin', [0, 0, 0], mark=[900, 0, 0], owner={'id': 0, 'at': [1200, 0, 0]}),
        # The mark out of sight: a cut; past the walking area: unreachable.
        scene('cut', [0, 0, 0], mark=[900, 0, 0], owner={'id': 0, 'at': [1200, 0, 0]}, sightToMark=False),
        # Someone of the scene that can't walk (seated) 0.3 m from where the player stays: too close.
        scene('close', [0, 0, 0], owner=owner, people=[{'id': 1, 'at': [30, 0, 0], 'lines': 2, 'walks': False}]),
        # A seated listener on the line from the eyes to the owner: the speaker hidden, and the three in a line.
        scene('hidden', [0, 0, 0], owner=owner, people=[{'id': 1, 'at': [150, 10, 0], 'lines': 0, 'walks': False, 'speaker': False}]),
        # No start: no prediction.
        {'id': 'nostart', 'people': []},
        # The graph's lines ahead (cw::LinesAhead): the owner speaks entry 0, speaker index 0 entry 1.
        scene('graph', [0, 0, 0], owner={'id': 0, 'at': [300, 0, 0], 'speakerIndex': -1},
              people=[{'id': 1, 'speakerIndex': 0, 'at': [250, 250, 0]}],
              graph={'entries': [{'speaker': -1, 'listener': -2, 'replies': [0]}, {'speaker': 0, 'listener': -2, 'replies': []}],
                     'replyEntries': [[1]]}, entry=0),
        # A speaker 3.5 m off toward the owner: walked into the circle; the same speaker a squadmate at the director's mark (`kept`): it stays.
        scene('walked', [0, 0, 0], owner=owner, people=[{'id': 1, 'at': [250, 250, 0], 'lines': 3}]),
        scene('kept', [0, 0, 0], owner=owner, people=[{'id': 1, 'at': [250, 250, 0], 'lines': 3, 'kept': True}]),
    ])
    check(out['stay']['opening'] == 'stay' and rules(out['stay']) == [], f"stay: {out['stay'].get('opening')} {rules(out['stay'])}")
    check(out['walkin']['opening'] == 'walk in' and out['walkin']['place'][0] == 900, f"walk-in to the mark: {out['walkin']}")
    check(out['cut']['opening'] == 'cut' and 'unreachable' in rules(out['cut']), f"cut, unreachable: {out['cut']}")
    check('too-close' in rules(out['close']), f"too-close: {rules(out['close'])}")
    check('speaker-hidden' in rules(out['hidden']), f"speaker-hidden: {rules(out['hidden'])}")
    check('in-a-line' in rules(out['hidden']), f"in-a-line: {rules(out['hidden'])}")
    check(out['nostart'].get('error') == 'no start', 'no start: no prediction')
    g = out['graph']
    check(g['shape'] != 'none' and len(g['spots']) == 2, f"the graph's speaker joins the circle: {g}")
    walked = next(s for s in out['walked']['spots'] if s['id'] == 1)
    kept = next(s for s in out['kept']['spots'] if s['id'] == 1)
    check(walked['walk'], f"a speaker 3.5 m off walks into the circle: {walked}")
    check(not kept['walk'] and kept.get('kept') and kept['at'][:2] == [250, 250], f"a kept squadmate stays at its mark: {kept}")


def test_input_rule():
    # A stage with nodes (ME2's): Node1 is Shepard's mark; the owner Node2 and the speakers after it (NODE_RULES['LE2'] = order);
    # the squad's tags counted, not placed; the player engages before the stage along its facing.
    row = {'key': 'tst_meeting', 'conv': {'speakers': ['hench_a', 'tst_guard'], 'starting': [0],
                                          'nodes': [{'speaker': -1, 'listener': -2, 'replies': []}], 'replyNodes': []},
           'starts': [{'package': 'BioD_Tst_100Room', 'stageAt': [0, 0, 0], 'stageYaw': 0.0, 'ownerAt': [500, 500, 0], 'ownerTag': 'tst_owner',
                       'stageNodes': [{'name': 'Node1', 'at': [100, 0, 0]}, {'name': 'Node2', 'at': [-100, 0, 0]},
                                      {'name': 'Node3', 'at': [0, 100, 0]}, {'name': 'cam1', 'at': [0, 0, 200]}]}]}
    pawns = {'BioD_Tst_100Room': [('BioPawn_7', 'tst_guard', [900, 900, 0], 0.0)]}
    s = ledger.scene_input('LE2', row, pawns, {})
    check(s['mark'] == [100, 0, 0] and s['markFrom'] == 'node1', f"the mark is Node1: {s['mark']}")
    check(s['owner']['at'][:2] == [-100, 0] and s['owner']['node'] == 2, f"the owner on Node2: {s['owner']}")
    check(len(s['people']) == 1 and s['people'][0]['at'][:2] == [0, 100] and s['people'][0]['speakerIndex'] == 1,
          f"the speaker on Node3: {s['people']}")
    check(s['squad'] == 1, f"the squad's tag counted: {s['squad']}")
    check(abs(s['start'][0] - 350) < 1 and s['engageHow'] == 'before the stage', f"engages before the stage: {s['start']}")
    # An event's originator away from the owner (a door): a step past it toward the scene.
    row['starts'][0]['via'] = {'originatorAt': [100, 1000, 0]}
    s = ledger.scene_input('LE2', row, pawns, {})
    check(s['engageHow'] == 'past the event' and abs(s['start'][1] - 700) < 1, f"past the door: {s['start']}")
    # How the scene starts (research/117 section 6): A on the owner, which the level stands 1 m from Node1: the player at the mark.
    rowa = {'key': 'tst_a', 'conv': row['conv'], 'starts': [dict(row['starts'][0], ownerAt=[150, 50, 0],
                                                                 via={'eventClass': 'BioSeqEvt_OnPlayerActivate', 'originatorAt': [150, 50, 0]})]}
    s = ledger.scene_input('LE2', rowa, pawns, {})
    check(s['engageHow'] == 'by A' and s['start'][:2] == [100, 0] and s['engageKnown'], f"A on the owner: at the mark: {s['start']}")
    # ... an owner the level stands 10 m from the mark: 1.5 m from the owner toward it (the opening's walk judged from there).
    rowa['starts'][0] = dict(rowa['starts'][0], ownerAt=[1100, 0, 0], via={'eventClass': 'SeqEvent_Used', 'originatorAt': [1100, 0, 0]})
    s = ledger.scene_input('LE2', rowa, pawns, {})
    check(s['engageHow'] == 'by A' and abs(s['start'][0] - 950) < 1, f"A on a far owner: 1.5 m toward the mark: {s['start']}")
    # ... an owner 50 m from its mark is no place to talk to it from (a scan's rotator, a far set): the mark.
    rowa['starts'][0] = dict(rowa['starts'][0], ownerAt=[5100, 0, 0], via={'eventClass': 'SeqEvent_Used'})
    s = ledger.scene_input('LE2', rowa, pawns, {})
    check(s['start'][:2] == [100, 0], f"A on an owner past 30 m: the mark: {s['start']}")
    # A remote event: no place of the player's; the mark, and not calibrated by the place rules.
    rowa['starts'][0] = dict(rowa['starts'][0], via={'eventClass': 'SeqEvent_RemoteEvent'})
    s = ledger.scene_input('LE2', rowa, pawns, {})
    check(s['engageHow'] == "not the player's" and not s['engageKnown'] and s['start'][:2] == [100, 0],
          f"a remote event: not the player's place: {s['engageHow']} {s['start']}")
    check(ledger.scene_input('LE1', rowa, pawns, {})['engageKnown'], "ME1's starts keep the census's rule")
    # ME3's stage on its owner's place: the mark 1 m before it.
    row3 = {'key': 'tst_talk', 'conv': {'speakers': [], 'nodes': [], 'replyNodes': []},
            'starts': [{'package': 'BioD_Tst_200Hub', 'stageAt': [0, 0, 0], 'stageYaw': 90.0, 'ownerAt': [10, 0, 0]}]}
    s = ledger.scene_input('LE3', row3, {}, {})
    check(s['markFrom'] == 'before the stage' and abs(s['mark'][1] - 100) < 1, f"ME3's mark before its stage: {s['mark']}")
    direct = dict(row3['starts'][0], ownerClass='SFXStuntActor', owner='Level.CustomName')
    by_tag = dict(row3['starts'][0], ownerAt=None, ownerTag='guest')
    cast = {direct['package']: [('SFXStuntActor_4', 'guest', [10, 0, 0], 90)]}
    inputs = [ledger.scene_input('LE3', dict(row3, starts=[start]), cast, {}) for start in (direct, by_tag)]
    ledger.mark_fixed([s] + inputs)
    check(all(i['owner'].get('fixed') for i in inputs), 'preserve owner class and tag-resolved actor identity')
    check(not s['owner'].get('fixed'), 'unknown owners remain unclassified')
    tagged = dict(row3, conv={'speakers': ['hench_a', 'missing', 'guest']},
                  starts=[dict(direct, ownerTag='hench_a')])
    cast = {direct['package']: [('Guest', 'guest', [200, 0, 0], 90, 'SFXStuntActor')]}
    s = ledger.scene_input('LE3', tagged, cast, {}, party={'hench_a'}, track_squad={'hench_a'})
    ledger.mark_fixed([s])
    check(s['owner']['also'] == 0 and s['squad'] == 0, 'do not also place the owner in the squad')
    check(s['people'][0]['fixed'] and s['people'][0]['speakerIndex'] == 2,
          'custom actor name retains stunt class and slot past an unresolved speaker')
    check(ledger.missing_slots({'nodes': [{'speaker': -1, 'listener': -2}]}) == set(),
          'owner and player do not require array slots')
    check(ledger.missing_slots({'speakers': ['guest', '?'], 'nodes': [
        {'speaker': 0, 'listener': 1}, {'speaker': 2, 'listener': -2}]}) == {1, 2},
          'warn on unresolved and out-of-range slots, including listeners')
    check(ledger.scene_input('LE3', {'key': 'x', 'conv': {}, 'starts': []}, {}, {}) is None, 'no start: no input')
    # The squad by rule (research/115): a hench_ tag in many maps or a slot tag is the squad; ME2's Wilson, a hench_ tag in one
    # map, is a person of his scene (placed on a node), not a squadmate.
    slots = re.compile(r'^hench(man)?_?[12]?$')
    scenes = {f'k{i}': {'conv': {'speakers': ['hench_a'], 'package': f'BioD_M{i:02d}_100'}, 'starts': []} for i in range(15)}
    scenes['w'] = {'conv': {'speakers': ['hench_wilson'], 'package': 'BioD_ProCer_300'}, 'starts': []}
    party = ledger.party_from_speakers(scenes, 15, slots)
    check(party == {'hench_a'}, f'a hench_ tag in 15 maps is the squad, in one not: {party}')
    roww = {'key': 'tst_wilson', 'conv': {'speakers': ['hench_a', 'hench_wilson', 'hench1'], 'starting': [0], 'nodes': [], 'replyNodes': []},
            'starts': [dict(row['starts'][0])]}
    roww['starts'][0].pop('via', None)
    pawnsw = {'BioD_Tst_100Room': [('BioPawn_9', 'hench_wilson', [800, 800, 0], 0.0)]}
    s = ledger.scene_input('LE2', roww, pawnsw, {}, party, slots)
    check(s['squad'] == 2 and [p['tag'] for p in s['people']] == ['hench_wilson'],
          f"the squad's tag and slot counted, Wilson a person: squad {s['squad']}, people {s['people']}")
    s = ledger.scene_input('LE2', roww, pawnsw, {})
    check(s['squad'] == 2 and s['people'] == [], f"without a party every hench tag is the squad (the rule before): {s['squad']}")
    # A squadmate's or a slot's gesture or facing
    # counts it for the scene, once however many tracks; a disabled track, a person of the scene and Shepard do not.
    lines = {('BioD_Cit_200.cit_garrus_d', 1): {'gestures': [{'actor': 'hench_garrus'}, {'actor': 'Hench_Garrus'}],
                                               'facings': [{'actor': 'hench_liara', 'disabled': True}]},
             ('BioD_Cit_200.cit_garrus_d', 2): {'gestures': [{'actor': 'hench1'}, {'actor': 'hench_aria'}, {'actor': 'player'}],
                                               'facings': [{'actor': 'hench_liara'}]},
             ('BioD_Nor_100.nor_joker_d', 3): {'gestures': [{'actor': 'hench_aria'}]}}
    norm = lambda a: (a or '').lower()
    key = lambda c: c[c.rfind('.') + 1:].lower().removesuffix('_d')
    by_scene = ledger.squad_from_tracks(lines, {'hench_garrus', 'hench_liara'}, slots, norm, key)
    check(by_scene == {'cit_garrus': {'hench_garrus', 'hench_liara', 'hench1'}},
          f"the squad by the tracks: its tags and slots once each, none from a person of the scene: {by_scene}")
    row3s = {'key': 'cit_garrus', 'conv': {'speakers': ['hench_garrus'], 'starting': [0], 'nodes': [], 'replyNodes': []},
             'starts': [dict(row['starts'][0])]}
    row3s['starts'][0].pop('via', None)
    s = ledger.scene_input('LE3', row3s, {}, {}, {'hench_garrus'}, slots)
    check(s['squad'] == 1, f"a squadmate speaking: one: {s['squad']}")
    s = ledger.scene_input('LE3', row3s, {}, {}, {'hench_garrus'}, slots, {'hench_garrus', 'hench_liara'})
    check(s['squad'] == 2, f"the speaker and the tracks counted once each, at most two: {s['squad']}")
    # The director's placement (the owner, 2026-12-06; game/SequelCircle.inc PutBackSquad): a hench_ tag outside the party (Wilson,
    # lent to the squad for a mission) is a candidate kept where the scene stands it; the party's squadmates stay the squad's,
    # counted, even with a free node of the stage's (kept there too, the sequels' scene checks regressed in every play).
    s = ledger.scene_input('LE2', roww, pawnsw, {}, party, slots)
    check(s['directorKept'] == ['hench_wilson'] and s['squad'] == 2,
          f"Wilson listed (a candidate: lent to the squad or not is the runtime's), the party counted: {s['directorKept']} squad {s['squad']}")
    s = ledger.scene_input('LE2', dict(row, starts=[dict(row['starts'][0], stageNodes=row['starts'][0]['stageNodes']
                                                         + [{'name': 'Node4', 'at': [0, -100, 0]}])]), pawns, {}, {'hench_a'}, slots)
    check(s['squad'] == 1 and s['directorKept'] == [] and not any(p.get('kept') for p in s['people']),
          f"a party squadmate with a free node: the squad's, not kept: squad {s['squad']}, people {s['people']}")
    check(ledger.scene_input('LE2', roww, pawnsw, {})['directorKept'] == [], 'without a party rule nothing is kept')


def test_rows_calibration_diff():
    row = {'kind': 'stage', 'verdict': 'world', 'sequel': 'world', 'world': True, 'hold': ['far'], 'start': [],
           'facts': {'shepWalked': 1}}
    preds = {'LE2:a': {'opening': 'cut', 'findings': [{'rule': 'too-close'}]}, 'LE2:b': {'opening': 'stay', 'findings': []}}
    check(ledger.predicted_rules(row, preds['LE2:a']) == ['cut', 'too-close', 'walk-out'], 'predicted rules: the finding, the cut, the walk')
    check(ledger.predicted_rules(dict(row, facts={}), preds['LE2:b']) == [], 'a move without his walking gesture is no walk-out')
    scenes = {'a': dict(row, hold=[]), 'b': dict(row, hold=[]), 'c': dict(row, hold=[])}
    plays = {('LE2', 'a'): [{'source': 'records', 'rules': ['too-close', 'face-off-you'], 'opening': 'cut',
                             'start': {'known': True, 'markM': 5.0, 'from': [10, 0, 0]}, 'people': []}],
             ('LE2', 'b'): [{'source': 'records', 'rules': ['too-close'], 'opening': 'stay',
                             'start': {'known': True, 'markM': 0.5, 'sight': True, 'from': [0, 20, 0]}, 'people': []},
                            {'source': 'records', 'rules': [], 'opening': 'stay', 'start': {}, 'people': []}],
             # c: begun 20 m from where a player engages (the runner's place): no answer for the place rules.
             ('LE2', 'c'): [{'source': 'records', 'rules': [], 'opening': 'cut', 'start': {'known': True, 'markM': 20.0, 'from': [2000, 0, 0]},
                             'people': []}]}
    inputs = {'LE2:a': {'start': [0, 0, 0]}, 'LE2:b': {'start': [0, 0, 0]}, 'LE2:c': {'start': [0, 0, 0]}}
    preds['LE2:c'] = {'opening': 'stay', 'findings': []}
    rows = ledger.build_rows('LE2', scenes, preds, plays)
    by = {r['key']: r for r in rows}
    check(by['a']['risk'] == 3 and by['a']['plays'] == 1 and by['b']['observedFreq'] == {'too-close': 0.5}, f'rows: {by}')
    lines = ledger.calibration(rows, inputs, preds, plays, 'LE2')
    text = '\n'.join(lines)
    check('too-close        1   0   1   1' in text, f'too-close tallied (one hit, one miss):\n{text}')
    check('unreachable      0   0   1   1' in text, f'unreachable from the records\' mark distance, c\'s runner start left out:\n{text}')
    check('cut              1   0   0   1' in text and "unreachable 2 plays begun at the runner's place" in text,
          f"cut over the plays begun where a player engages:\n{text}")
    lines = ledger.calibration(rows, dict(inputs, **{'LE2:a': {'start': [0, 0, 0], 'engageKnown': False}}), preds, plays, 'LE2')
    text = '\n'.join(lines)
    check('unreachable      0   0   0   1' in text and 'scenes no player starts where he stands' in text,
          f"a scene no player starts where he stands: not judged by the place rules:\n{text}")
    check('face-off-you' in text, f'an observed-only rule listed:\n{text}')
    folder = tempfile.mkdtemp(prefix='mevr-scene-ledger-')
    a, b = os.path.join(folder, 'a.jsonl'), os.path.join(folder, 'b.jsonl')
    with open(a, 'w', encoding='utf-8') as f:
        f.write(json.dumps({'id': 'LE2:a', 'predicted': ['too-close']}) + '\n' + json.dumps({'id': 'LE2:b', 'predicted': []}) + '\n')
    with open(b, 'w', encoding='utf-8') as f:
        f.write(json.dumps({'id': 'LE2:a', 'predicted': []}) + '\n' + json.dumps({'id': 'LE2:b', 'predicted': ['in-a-line']}) + '\n')
    buf = io.StringIO()
    with redirect_stdout(buf):
        code = ledger.diff([a, b])
    out = buf.getvalue()
    check(code == 1 and '+ LE2:b: in-a-line' in out and '- LE2:a: too-close' in out, f'diff:\n{out}')


def test_canary_windows():
    """The broken runs' windows (lane RUNS2): from the runner's entry windows and the canary results files (a line without
    `until` ends at the next line's `since`, the last after CANARY_TAIL_MIN); records and log plays inside them are left out."""
    import datetime
    local = tempfile.mkdtemp(prefix='mevr-scene-ledger-')
    os.makedirs(os.path.join(local, 'MEVR', 'canaries'))
    with open(os.path.join(local, 'MEVR', 'canaries', 'LE3-20261129-094928.jsonl'), 'w', encoding='utf-8') as f:
        f.write(json.dumps({'canary': 'a', 'since': '2026-11-29T09:50:00'}) + '\n')
        f.write(json.dumps({'canary': 'b', 'since': '2026-11-29T09:55:00'}) + '\n')
        f.write(json.dumps({'canary': 'c', 'since': '2026-11-29T10:30:00', 'until': '2026-11-29T10:33:00'}) + '\n')
    with open(os.path.join(local, 'MEVR', 'audit-entries.jsonl'), 'w', encoding='utf-8') as f:
        f.write(json.dumps({'game': 'LE2', 'key': 'k', 'canary': None, 'since': '2026-11-29T11:00:00', 'until': '2026-11-29T11:05:00'}) + '\n')
        f.write(json.dumps({'game': 'LE2', 'key': 'k', 'canary': 'd', 'since': '2026-11-29T12:00:00', 'until': '2026-11-29T12:05:00'}) + '\n')
    w = ledger.canary_windows(local)
    t = datetime.datetime.fromisoformat
    check(len(w) == 4, f'four windows (the set entry with no canary is none): {w}')
    check(ledger.in_windows(t('2026-11-29T09:54:59'), w) and ledger.in_windows(t('2026-11-29T09:59:00'), w)
          and not ledger.in_windows(t('2026-11-29T10:01:00'), w), 'without until: to the next since, at most CANARY_TAIL_MIN (5)')
    check(ledger.in_windows(t('2026-11-29T12:01:00'), w) and not ledger.in_windows(t('2026-11-29T11:01:00'), w),
          "the runner's canary window counts, a set entry's doesn't")
    # A stretch's log by its session's stamp (a line past midnight is the next day's); a record by its file name's stamp.
    day = ledger.log_day(os.path.join(local, 'MEVR', 'sessions', '20261128-234656-167-LE2-reach1-le2', 'logs', 'LE2MEVR.log'))
    check(ledger.log_when(day, 23 * 3600 + 50 * 60) == t('2026-11-28T23:50:00') and ledger.log_when(day, 600) == t('2026-11-29T00:10:00'),
          f'the log clock to a date: {day}')
    stances = os.path.join(local, 'stances')
    os.makedirs(stances)
    rec = {'game': 'LE2', 'conversation': 'BioConversation x_d.x_dlg', 'number': 1, 'tag': 'tick', 'seconds': 1.0, 'opening': 'stay',
           'player': {'at': [0, 0, 0], 'yaw': 0, 'eyes': [0, 0, 0], 'bodyFromEyesM': 0.1}, 'people': []}
    for name in ('2026-11-29_12-01-00-000-1-x.json', '2026-11-29_13-01-00-000-1-x.json'):
        with open(os.path.join(stances, name), 'w', encoding='utf-8') as f:
            json.dump(rec, f)
    kept = ledger.observed_records(stances, w)
    every = ledger.observed_records(stances)
    check(sum(len(v) for v in kept.values()) == 1 and sum(len(v) for v in every.values()) == 2,
          f'a record in a canary window is left out: {dict(kept)} / {dict(every)}')
    # Step 3's tables (`plays`): a play by the reach runner's A, one by its fallback, one of a set entry under its own key; a rule the
    # scene's baseline holds is excused, an absolute one never.
    recs = []
    for i, name in enumerate(('2026-11-29_14-00-00-000-1-x.json', '2026-11-29_14-10-00-000-1-x.json', '2026-11-29_14-20-00-000-1-x.json')):
        r = dict(rec, number=i + 1, _file=os.path.join(stances, name))
        recs.append(r)
    entries = [{'game': 'LE2', 'key': 'LE2:x', 'id': 'two', 'since': t('2026-11-29T14:19:00'), 'until': t('2026-11-29T14:21:00')}]
    reach = [(t('2026-11-29T13:59:00'), t('2026-11-29T14:01:00'), {'by': 'A', 'folder': 'conversation-walk-reach-135900'}),
             (t('2026-11-29T14:09:00'), t('2026-11-29T14:11:00'), {'by': 'the event fired', 'folder': 'conversation-walk-reach-140900'})]
    base = {'LE2:x_dlg': {'findings': ['face-off-you', 'walk-off-ledge']}, 'LE2:x_dlg#two': {'findings': []}}
    real = ledger.audit.findings
    ledger.audit.findings = lambda records: [{'rule': 'face-off-you'}, {'rule': 'walk-off-ledge'}]
    try:
        rows = ledger.plays_table('LE2', ledger.audit.group(recs), entries, reach, {'x': 'framed'}, base)
    finally:
        ledger.audit.findings = real
    by = [(r['by'], r['key'], r['open']) for r in rows]
    check(by == [('A', 'LE2:x_dlg', ['walk-off-ledge']), ('fallback', 'LE2:x_dlg', ['walk-off-ledge']),
                 ('set', 'LE2:x_dlg#two', ['face-off-you', 'walk-off-ledge'])], f'the plays: {by}')
    table = '\n'.join(ledger.plays_report(rows))
    check('| framed | 2 | 3 | 3 (100%) | 1 (1) / 1 (1) / 1 (1) |' in table, f'the kind row:\n{table}')


def test_spatial(exe):
    judge = runpy.run_path(os.path.join(HERE, '..', 'tools', 'scene-judge.py'))
    spatial = judge['spatial']

    def probe(angle=0, error=95, walks=True, gap=0, people=(), cues=(), sequence=(), errors=(), **overrides):
        times = range(0, 2*len(errors), 2) if errors else (0, 2, 4, 6)
        b = dict(start=0, actor=1, peer=0, role='speaker',
                 samples=[[s, 2, 0, 0, errors[i] if errors else error, 0, False, None] for i, s in enumerate(times)])
        f = dict(at=[200, 0, 0], eyes=[0, 0, 80], yaw=180-angle, headAbove=75, walks=walks, fixed=False,
                 owner=False, elsewhere=False, composed=False, moving=False, scale=100, gap=gap, bodyTarget=bool(gap),
                 playerYaw=0, settled=True, cut=1, playerDirected=True,
                 others=people, identities=list(range(len(people))))
        f.update(overrides)
        frames = [dict(f, seconds=s) for s in times]
        for frame, change in zip(frames, sequence):
            frame.update(change)
        spatial.predict(exe, [frames])
        args = (b, dict(match='entry', cues=cues), judge['decide'](b), frames)
        row = spatial.rank(*args)
        before = json.dumps(frames)
        control = spatial.displaced_target_control(*args, row)
        check(before == json.dumps(frames), 'control preserves original evidence')
        row['control'] = control
        return row

    check(probe(error=10)['decision'] == 'preserve', 'clear exchange remains intact')
    check(probe(error=10)['control']['decision'] == 'eye_target', 'control detects injected displacement')
    check(probe(gap=.6)['decision'] == 'eye_target', 'displaced body target first')
    check(probe(angle=120)['decision'] == 'head', 'neck reaches within 35 degrees without a body turn')
    check(probe(angle=121)['decision'] == 'body', 'body only beyond head reach')
    check('speaker_behind' in probe(playerYaw=150)['defects'], 'directed speaker behind player')
    check('speaker_behind' not in probe(playerYaw=150, playerDirected=False)['defects'], 'third party behind player')
    for key, values in [('playerDirected', [True, False, True, False]), ('cut', [1, 2, 3, 4])]:
        interrupted = probe(playerYaw=150, sequence=[{key: v} for v in values])
        check('speaker_behind' not in interrupted['defects'], 'behind requires continuity across samples')
    check(probe(angle=60, walks=False)['decision'] == 'head', 'held head within glance')
    def glance(angles, errors):
        return probe(walks=False, sequence=[dict(yaw=180-a) for a in angles], errors=errors)
    outside = glance([71]*4+[69], [95]*4+[5])
    check(outside['outsideOnly'] and not outside['defects'], 'no debt accumulated outside glance')
    inside = glance([69]*4+[71], [95]*5)
    check(inside['decision'] == 'head' and inside['faceWindows'] == [dict(first=0, last=3, recovered=False)],
          'leave glance without losing the earlier eligible interval')
    check(glance([69, 69, 71, 69, 69], [95]*5)['decision'] == 'preserve', 'never join two short glances')
    recovered = probe(errors=[95]*4+[5])
    check(recovered['decision'] == 'preserve' and 'recovered' in recovered['constraints'], 'natural return')
    check(probe(cues=['performance'])['decision'] == 'preserve', 'protect ongoing performance')
    check(probe(cues=['performance'], gap=.6)['decision'] == 'eye_target', 'separate target from pose')
    held = probe(angle=150, walks=False)
    check(held['attentionExempt'] and held['decision'] == 'preserve' and 'face' not in held['defects'],
          'held pose outside glance does not owe a turn or look')
    for lock in (dict(elsewhere=True), dict(composed=True), dict(cues=['authored_facing']),
                 dict(cues=['paired_animation']), dict(moving=True), dict(headAbove=None), dict(at=[401, 0, 0]),
                 dict(settled=False), dict(people=[[None, 0, 0]])):
        check(probe(angle=150, **lock)['decision'] == 'preserve', f'no turn under constraint {lock}')
    crowded = probe(error=10, people=[[100, 0, 0]])
    check(not probe(error=10, people=[[100, 0, 0]], cues=['performance'])['provisional'],
          'preserve ongoing performance during occlusion')
    other = probe(error=10, at=[0, 260, 0], yaw=-90, people=[[0, 130, 0]])
    check(other['provisional'] and other['choices'][4]['provisionalSite'] != crowded['choices'][4]['provisionalSite'],
          'separate approach from another direction and range')
    repeat = probe(error=10, people=[[100, 0, 0]])
    check(crowded['moveKey'] == repeat['moveKey'] != other['moveKey'], 'group identical site proposals')
    check(all(all(pair) for pair in crowded['offsetBlocked']), 'centered blocker affects both offsets')
    side = dict(eyes=[0, 0, 80], playerYaw=0, others=[[100, 40, 0]])
    check(spatial.planar_pair(side, [200, 0, 0]) == [False, True], 'edge blocker affects one offset')
    check(crowded['provisional'] and crowded['decision'] == 'preserve' and 'occlusion' in crowded['residual'],
          'projected sidestep awaits floor, nav and stereo validation')
    for lock in (dict(owner=True), dict(composed=True), dict(walks=False), dict(cues=['placement_key'])):
        check(not probe(error=10, people=[[100, 0, 0]], **lock)['provisional'], f'no reposition {lock}')
    check(spatial.swept_distance([0, 0], [200, 0], [100, -200], [100, 200]) == 0,
          'two crossing paths with clear endpoints')
    check(spatial.swept_distance([0, 0], [200, 0], [10, 90], [140, 90]) == 90,
          'a safe parallel path')


def test_director(exe):
    from pathlib import Path
    spec = importlib.util.spec_from_file_location('sim', os.path.join(HERE, '..', 'tools', 'scene_sim.py'))
    sim = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sim)
    import scene_observer as observer
    import scene_formation as formation
    import scene_transfer as transfer
    import scene_events as events
    import scene_navigation as nav

    # Same display tag, different placed actors. Alternates from another level
    # must never be merged into a larger formation.
    with tempfile.TemporaryDirectory() as folder:
        scan = Path(folder)/'scan.jsonl'
        rows = [dict(game='LE2',kind='start',package=p,conv='meeting') for p in ('A','B')]
        rows += [dict(game='LE2',kind='pawn',package='A',name=f'person{i}',tag=tag,at=[x,0,0],yaw=180)
                 for i,(x,tag) in enumerate([(200,'guard'),(300,'guard'),(400,'lead'),(1201,'other')])]
        scan.write_text('\n'.join(json.dumps(r) for r in rows+[rows[2]]),encoding='utf8')
        try:
            events.nearby(scan,'LE2','meeting',[0,0,0],{'lead'})
            check(False,'ambiguous start package accepted')
        except ValueError:
            pass
        audience = events.nearby(scan,'LE2','meeting',[0,0,0],{'lead'},'A')['candidates']
        check(len(audience)==2 and audience[0]['name']!=audience[1]['name'],'nearby actors by object identity')
    arrangement = dict(id='group',start=[0,900,0],mark=[0,900,0],owner=dict(id=-1,at=[0,0,0],yaw=0),
                       people=[dict(id=1,at=[400,0,0],yaw=180,lines=0)])
    for size in (0,1,2):
        r = formation.predict(Path(exe),dict(arrangement,bystanders=audience[:size]))
        check(r['holdFormation']==(size==2) and len(r['spots'])==2 and r['bystanders']==size,
              'bystanders can complete an audience without receiving positions')

    request = [dict(ms=300,kind='walk goal',at=[600,0,0])]
    options = nav.alternatives([0,0,0],[200,0,0],request)
    check(set(options['routes'])=={'stop','pass'} and abs(options['routes']['stop'][-1][1]-132)<1e-6 and
          options['ifStoppedMs']==5233,'independent stop and pass alternatives with a delayed stall')
    check('stop' not in nav.alternatives([0,0,0],[50,0,0],request)['routes'],
          'initial overlap is not a new collision')
    obstruction = dict(ms=1000,kind='obstructed',hit=dict(cm=31.5))
    check(not nav.alternatives([0,0,0],[200,0,0],request+[obstruction])['routes'],
          'wall first excludes player contact')
    audit = nav.progress(request+[dict(ms=800,kind='retry'),dict(ms=3200,kind='stalled')],
                         [(300,[50,0,0]),(800,[0,0,0]),(900,[7,0,0]),(1200,[8,0,0]),(3100,[10,0,0])])
    check(audit[0]['quietMs']==2000 and audit[0]['samples']==4,'progress resets at retry and eight cm')

    class Corridor:
        def __init__(self,wall=None):
            self.wall = wall

        def sweep(self,start,end):
            return dict(cm=self.wall) if self.wall is not None else None

    step = nav.precise_step([0,0,0],[200,0,0],[600,0,30],Corridor(150))
    check(step['reason']=='player clearance' and step['route'][-1]==[4.4,132,0,0] and
          step['terminalAfterMs']==6267,'30 cm/s precise step stalls after last full progress interval')
    check(nav.precise_step([0,0,0],[200,0,0],[600,0,0],Corridor(50))['reason']=='static obstruction',
          'wall before player')
    check('route' not in nav.precise_step([0,0,0],[50,0,0],[600,0,0],Corridor()),
          'decline an approaching overlap')
    clear = nav.precise_step([0,0,0],[100,0,300],[85,0,0],Corridor())
    check(clear['outcome']=='arrived' and clear['terminalAfterMs']==2000,'precise arrival on separate floor')
    switch = request+[dict(ms=800,kind='retry')]
    samples = [(500,[99,0,0]),(1800,[30,0,0]),(2400,[48,0,0]),(2800,[99,0,0])]
    prefix = nav.retry_score(clear,switch,samples,2800)
    actual = nav.retry_score(clear,switch+[dict(ms=2700,kind='stalled')],samples,3000)
    check(prefix['expectedMs']==actual['expectedMs']==2800 and actual['timingErrorMs']==100 and
          actual['samples']==2 and actual['error']['peakCm']==0,'outcome only censors and checks retry prediction')
    check(nav.retry_score(clear,request,samples,3000) is None and
          nav.retry_score(clear,switch,samples,700) is None,'no switch or prior placement excludes retry scoring')

    def formation_case(**changes):
        person = dict(id=1, at=[300,0,0], foot=[60,0,0], party=True, inScene=True,
                      floor=True, squad=True, lines=1)
        person.update(changes)
        return dict(id='sample',start=[0,0,0],mark=[0,0,0],footEyes=[-30,0,85],
                    owner=dict(id=-1,at=[-250,0,0]),people=[person])

    normal = formation.predict(Path(exe),formation_case())
    check(normal['viewer'] == [-30,0,0] and normal['place'] == [0,0,0], 'formation uses eyes and opening uses feet')
    check(normal['spots'][1]['from'] == [60,0,0] and normal['spots'][1]['restore']=='foot', 'party restored')
    for changes,action in ((dict(party=False),'director'),(dict(floor=False),'unchanged'),
                           (dict(foot=[201,0,0]),'unchanged'),(dict(foot=[200,0,0]),'foot'),
                           (dict(foot=[1001,0,0]),'unchanged'),(dict(foot=[0,0,201]),'unchanged'),
                           (dict(trackMoved=True),'unchanged')):
        spot = formation.predict(Path(exe),formation_case(**changes))['spots'][1]
        check(spot['restore']==action, 'restoration gate '+str(changes))
    cut = dict(formation_case(),mark=[5000,0,0])
    check(formation.predict(Path(exe),cut)['spots'][1]['restore']=='unchanged','no restoration on cut')
    walk = {'from':[0,0,3],'at':[300,400,3],'walk':True,'delayS':1}
    check(formation.position(walk,0,100,100)==[0,0,3] and
          formation.position(walk,2,100,100)==[60,80,3] and
          formation.position(walk,20,100,100)==[240,320,3], 'delay, in-flight movement and stopping short')
    straight = formation.path(walk,100,100)
    check(formation.around_player(straight,[500,0,0],100,60)==straight, 'clear path unchanged')
    curve = formation.around_player(straight,[120,160,0],100,60)
    check(len(curve)>3 and curve[-1][0]>straight[-1][0] and curve[-1][1:]==straight[-1][1:] and
          formation.along(curve,0.5)==walk['from'], 'player detour preserves delay and endpoint')
    check(formation.around_player(straight,[240,320,0],100,60) is None, 'blocked endpoint stays unresolved')
    group = [dict(id=i,tag=t,at=[x,0,0],yaw=0,hidden=False)
             for i,(t,x) in enumerate([('player',0),('host',-200),('helper',300)])]
    opening = dict(ms=0,entry=0,owner=1,people=group)
    graph = dict(name='test',speakers=['helper'],entries=[dict(speaker=0,replies=[])],replies=[])
    reference = dict(game='LE2',scenes=['test'],observation=dict(mode='cinema',frames=[opening]))
    foot = dict(player=[0,0,0],eyes=[-30,0,90],playerAgeMs=25,ageMs=25,
                squad=[dict(tag='helper',at=[60,0,0],party=True)])
    inputs,tags,missing = formation.request(reference,foot,graph,0)
    requests = [dict(ms=0,kind='walk goal',at=[500,0,0]),dict(ms=500,kind='retry'),
                dict(ms=1000,kind='stalled'),dict(ms=2000,kind='walk goal',at=[-500,0,0]),
                dict(ms=3000,kind='place',at=[90,0,0])]
    positions,trace = events.run([0,0,0],requests,[500,1000,1900,2500,3000,4000])
    check([p[0] for p in positions]==[22.5,45,45,22.5,90,90] and trace[1]['state']=='retrying',
          'retry, stall, superseding command and instantaneous placement')
    for bad in ('arrived','stalled','retry','refused'):
        try:
            events.run([0,0,0],[dict(ms=0,kind=bad)],[])
            check(False,'accepted outcome without active command')
        except ValueError:
            pass
    moved = [dict(group[0],at=[900,0,0]),*group[1:]]
    stage = dict(reference,observation=dict(mode='cinema',frames=[
        opening,dict(opening,ms=1200),dict(opening,entry=1,ms=1300,people=moved),
        dict(opening,entry=1,ms=2250,people=moved),dict(opening,entry=1,ms=2350,people=moved)]))
    estimate = events.forecast(Path(exe),stage,foot,graph)
    check(estimate['placementMs']==1200 and estimate['clear'][0]['ms']==2300 and
          estimate['clear'][0]['decision']=='walk in' and estimate['blocked'][0]['decision']=='cut',
          'retain short opening and branch only after a stable request')
    walkin = events.forecast(Path(exe),stage,dict(foot,player=[-900,0,0],eyes=[-930,0,90]),graph)
    check(walkin['opening']=='walk in' and walkin['cast']['player']['at'][0]==-900 and walkin['mark'][0]==0,
          'walk-in marker and stationary body are independent')
    scene = [dict(conversation='BioConversation test')]
    source = dict(stage,scenes=scene,observation=dict(stage['observation'],digest='cinema'))
    take = dict(source,observation=dict(mode='world',digest='test',interventions=[],
                frames=[dict(f,held=True) for f in source['observation']['frames']]))
    before = json.dumps(estimate)
    report = events.compare(estimate,source,take,{})
    check(json.dumps(estimate)==before and report['actors']['player']['forecast']['clear']['error']['lastCm']==900
          and report['actors']['player']['forecast']['blocked']['error']['lastCm']==0 and
          '<polyline' in events.review([report]),'both scenarios survive scoring even when only one fits')
    try:
        events.forecast(Path(exe),reference,foot,graph)
        check(False,'truncated opening treated as a short entry')
    except ValueError:
        pass
    prediction = formation.predict(Path(exe),inputs)
    check(not missing and tags[1]=='helper' and prediction['spots'][1]['lines']==1,
          'formation uses graph lookahead and on-foot tags')
    observed = dict(reference,observation=dict(mode='world',frames=[dict(opening,held=True)]))
    scores,_ = formation.score(reference,observed,prediction,tags,0,45,85)
    check(scores[0]['actors']['helper']['motionCm']==240, 'scoring cannot feed actor outcome into prediction')
    frozen = dict(transfer.FROZEN, scene='test', game='LE2', world='w', cinema='c', spots=[],
                  roster='observed', unboundSquad=[], opening='stay', shape='triangle', commands={},
                  paths={'helper':[[0,60,0,0]]},
                  detours={'helper':[[0,60,0,0]],'player':[[0,100,0,0]]})
    capture = dict(game='LE2',observation=dict(mode='world',digest='w',foot=foot,interventions=[],
                   frames=[dict(opening,ms=t,held=True) for t in (0,2000,2100)]))
    metrics = transfer.batch([(frozen,capture)])['cases'][0]['actors']
    scene_id = [dict(conversation='BioConversation short')]
    short = dict(reference,scenes=scene_id,observation=dict(mode='cinema',digest='short',
                 frames=[opening,dict(opening,entry=1,ms=1250)]))
    short_run = dict(capture,scenes=scene_id)
    miss = transfer.short_opening(short,short_run)
    check(miss['nextEntryMs']==1250 and 'Unscored' in transfer.review([miss]),
          'unsupported short openings remain visible without fitting a new time')
    try:
        transfer.short_opening(dict(reference,scenes=scene_id),short_run)
        check(False,'incomplete capture counted as a short opening')
    except ValueError:
        pass
    check(metrics['helper']['samples']==2 and metrics['helper']['paths']['medianCm']==240 and
          metrics['player']['paths']['peakCm']==100, 'transfer includes stationary and player errors')
    for cases in ([(frozen,capture)]*2,[(dict(frozen,stopCm=10),capture)],[(dict(frozen,world='wrong'),capture)]):
        try:
            transfer.batch(cases)
            check(False,'invalid transfer comparison accepted')
        except ValueError:
            pass
    for invalid in (dict(foot,ageMs=5001),dict(foot,eyes=None),dict(foot,squad=foot['squad']*2)):
        try:
            formation.request(reference,invalid,graph,0)
            check(False,'invalid formation evidence accepted')
        except ValueError:
            pass

    def recording(mode, game='LE2'):
        world = mode == 'world'
        lines = [f'director observer: conversation 1 (BioConversation test) begins: {mode} {game}']
        for i in range(4):
            actor = dict(tag='cast', id=1, at=[17 + 3*world, 15 + 4*world, 0], yaw=0, pelvis=None, head=None)
            lines.append('director sample: '+json.dumps(dict(frame=i, ms=i*100, entry=i//2, held=world,
                                                            source=world, people=[actor])))
        return '\n'.join(lines+['director end: 4 window'])

    for game in ('LE1', 'LE2', 'LE3'):
        cinema = observer.extract(recording('cinema', game))
        world = observer.extract(recording('world', game))
        delta = observer.pair(cinema, world)
        check(delta['entries'][1]['actors']['cast']['medianCm'] == 5 and
              cinema['people'][0]['rows'][0][7] is None, 'observer distance and absent bones')
    raw = recording('cinema')
    diagnostic = 'conversation world: squad: test moved\n'
    annotated = recording('world').replace('director sample:', diagnostic+'director sample:')
    notes = observer.extract(annotated)['observation']['interventions']
    check(notes[1]['afterMs'] == 0 and notes[1]['beforeMs'] == 100, 'log events bounded by samples')
    goal = "ai walk: Actor walks 1.23 m to (3, -4, 5) with the game's AI\n"
    actual = observer.extract(recording('world').replace('director sample:',goal+'director sample:',1))
    cycle = goal+"ai walk: Actor's goal cleared by the AI at once: the precise step instead\nai walk: Actor stalled (stalled)\n"
    replay = observer.extract(recording('world').replace('director sample:',cycle+'director sample:',1))
    mapped,unknown = events.commands(replay,{'Actor':'helper'},[])
    check([e['kind'] for e in mapped['helper']]==['walk goal','retry','stalled'] and not unknown and
          events.commands(replay,{},[])[1]==['Actor'], 'preserve command lifecycle and require explicit bindings')
    plan = dict(spots=[dict(at=[0,0,5],walk=True,restore='foot')])
    check(formation.goal_check(plan,actual)['singleGoalXYCm']==5,'logged goal scored independently')
    plan['spots'] *= 2
    check(formation.goal_check(plan,actual)['singleGoalXYCm'] is None,'multiple walks remain unbound')
    issued = [dict(kind='walk goal',detail=name+' walks 1 m',at=[x,0,0])
              for name,x in [('B',0),('A',3),('A',0)]]
    counts = transfer.destinations(plan,issued)
    check(counts['exactXY']==1 and counts['subsequent']==1 and counts['initialActors']==2,
          'do not match duplicate goals or later commands as initial destinations')
    for bad in (raw+raw, raw.replace('window','lost'), raw.replace('4 window','5 window'),
                raw.replace('"source": false','"source": true'), raw.replace('"held": false','"held": true'),
                raw.replace('"ms": 100','"ms": 0'), raw.replace('cinema','world'),
                raw.replace('director sample:', diagnostic+'director sample:')):
        try:
            observer.extract(bad)
            check(False, 'invalid capture accepted')
        except ValueError:
            pass
    try:
        observer.pair(observer.extract(raw), world)
        check(False, 'cross-game observation accepted')
    except ValueError:
        pass
    program = Path(exe)
    mark = dict(distanceCm=2300, riseCm=0, floor=False, sight=False, guarded=False, people=1,
                local=True, recentBlack=False)
    results = sim.native(program, [dict(placement=dict(mark, **changes)) for changes in
                                   ({}, {'local': False}, {'floor': True}, {'recentBlack': True}, {'people': 0})])
    check(results[0] == {'current': 'cut', 'placement': 'stay'}, 'extra cannot justify an unsupported destination')
    check(all(r['current'] == r['placement'] for r in results[1:]), 'preserve control decisions')
    probe, = sim.placements(program, [dict(placement=dict(mark, people=0))], True)
    check(probe['inputs']['placement']['people'] == 0 and len(probe['alternatives']) == 6
          and [a['changed'] for a in probe['alternatives'] if a['decisions'] == results[0]] == ['people'],
          'only the nearby-people variation changes the placement policy result')
    graph = dict(starting=[0], entries=[dict(exportId=1, speaker=-1, listener=-2, replies=[0]),
                                       dict(exportId=2, speaker=-1, listener=-2, replies=[])],
                 replies=[dict(type='REPLY_AUTOCONTINUE', entries=[1], exportId=3)])
    try:
        list(sim.route(graph, ['E0', 'R0', 'E0']))
        check(False, 'unlinked jump refused')
    except ValueError:
        pass
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder)/'data'
        start = dict(kind='start', conv='test', stageNodes=[dict(name='Node1', at=[-140,0,0], yaw=0),
                                                          dict(name='Node2', at=[0,0,0], yaw=0)])
        rows = [start, dict(kind='conversation', game='LE2', name='test', speakers=[], **graph),
                dict(kind='line', game='LE2', conversation='test', node=1, length=2, cuts=[.7], gestures=[]),
                dict(kind='line', game='LE2', conversation='test', node=2, length=1, gestures=[],
                     facings=[dict(actor='Owner', keys=[dict(t=0, node='Node2', apply=True, ori=15),
                                                      dict(t=1.1, node='Node1', apply=True, ori=90)])])]
        path.write_text(''.join(json.dumps(r)+'\n' for r in rows))
        compiled = sim.compile_scene('LE2', 'test', path, [path], ['E0','R0','E1'], 3)
        check(compiled['seconds'] == 3 and compiled['events'][-1]['outside'], 'auto edge has no wait, late key flagged')
        cast = compiled['initial']
        motion = {'still': [[0,0,0]], 'retreat': [[0,0,0],[.5,-400,0]], 'repeat': [[0,0,0]]}
        held = sim.replay(compiled, program, motion, cast, 30)['runs']
        check(held['still']['turns'] == 0, 'conservative held binding')
        cast['owner']['free'] = True
        runs = sim.replay(compiled, program, motion, cast, 30)['runs']
        check(runs['still'] == runs['repeat'], 'state isolated between deterministic takes')
        check(runs['still']['turns'] == 1 and runs['retreat']['turns'] == 0, 'movement changes reface decision')
        frames = runs['still']['frames']
        check(not any(f['actors']['owner']['began'] for f in frames[:30]), 'respect dwell')
        check(all(f['actors']['owner']['protected'] and f['actors']['owner']['yaw'] == 15 for f in frames[60:]),
              'authored yaw survives simulated input')
        check(frames[21]['actors']['owner']['x'] == 0, 'a camera cut does not move the actor')
        compiled['events'][-2].update(x=120)
        literal = sim.replay(compiled, program, motion, cast, 30)['runs']['still']['frames'][60]
        staged = sim.replay(compiled, program, motion, cast, 30, True)['runs']['still']['frames'][60]
        check(literal['actors']['owner']['x'] == 120 and staged['actors']['owner']['x'] == 0,
              'native stage-once rule suppresses a nearby displacement')
        trail = dict(kind='mevr-scene-trail', version=2, game='LE2', ended=1,
                     scenes=[dict(scene=1, conversation='BioConversation test')],
                     lines=[dict(scene=1, t=-2.4, entry=0), dict(scene=1, t=-1, entry=1)],
                     columns=['t','x','y','yaw','entry'],
                     people=[dict(scene=1, tag='cast', rows=[[-2.4,17,15,0,0],[-1,0,0,15,1]])])
        source = Path(folder)/'trail'
        source.write_text(json.dumps(trail))
        aligned = sim.compile_scene('LE2','test',path,[path],['E0','R0','E1'],0,source,{'owner':'cast'})
        check(aligned['seconds'] == 2.4 and aligned['initial']['owner']['x'] == 17, 'auto timing and first position')
        result = sim.replay(aligned, program, motion, aligned['initial'], 30)
        measured = sim.compare(result, trail, {'owner':'cast'})
        check(measured[1]['driftS'] == 0 and measured[0]['actors']['owner']['medianXYCm'] == 0, 'trail clock')
        check(measured[0]['actors']['owner']['maxXYCm'] == 0, 'peak placement error')
        observation = observer.extract(raw)
        source.write_text(json.dumps(observation))
        base = sim.compile_scene('LE2','test',path,[path],['E0','R0','E1'],0,source,{'owner':'cast'})
        check(base['calibration']['mode'] == 'cinema', 'cinema provenance')
        base['events'].insert(0, dict(t=0,kind='mark',actor='player',x=3,y=4))
        pure = sim.replay(base, None, {'still': [[0,0,0]]}, base['initial'], 30)['runs']['still']
        check(pure['turns'] == 0 and pure['frames'][-1]['player'] == [3,4], 'original marks without MEVR')
        try:
            sim.replay(base, None, motion, base['initial'], 30, True)
            check(False, 'mixed cinema replay accepted')
        except ValueError:
            pass
        for invalid in (observation, trail, observer.extract(recording('world'))):
            try:
                sim.compare(dict(result, scene=base), invalid, {'owner':'cast'})
                check(False, 'reuse or mixed mode validation')
            except ValueError:
                pass
        trail['lines'] *= 2
        try:
            sim.compare(result, trail, {'owner':'cast'})
            check(False, 'ambiguous sequence rejected')
        except ValueError:
            pass


def main():
    if len(sys.argv) < 2 or not os.path.exists(sys.argv[1]):
        print('usage: ScenePredictTests.py <mevr-scene-predict.exe>')
        return 2
    test_predictor(sys.argv[1])
    test_director(sys.argv[1])
    test_spatial(sys.argv[1])
    distant = scene('distant', [0, 0, 0], owner={'id': 0, 'at': [450, 0, 0], 'yaw': 0})
    forecast = predict(sys.argv[1], [distant])['distant']
    check(not forecast['looks'][0]['turns'] and 'face-off-you' in rules(forecast), 'outside the live turn radius')
    probe = subprocess.run([sys.argv[1], '--attention'], text=True, capture_output=True, check=True,
                           input='75 0 0 0 100 150\n75 1 0 0 100 150\n45 0 0 0 60 150\n75 1 0 1 20 150\n')
    check(probe.stdout.splitlines() == ['0 0 0', '1 1 1', '1 1 0', '0 0 0'], 'held, free, seated and other target')
    test_input_rule()
    test_rows_calibration_diff()
    test_canary_windows()
    print('scene predictor tests:', 'FAILED ' + str(len(failures)) if failures else 'ok')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
