# SPDX-License-Identifier: MIT
"""Synthetic only. Never use a credential or call a model during CTest."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('judge', Path(__file__).resolve().parents[1]/'tools/scene-judge.py')
j = importlib.util.module_from_spec(spec)
spec.loader.exec_module(j)
import scene_corpus as corpus
import scene_motion as motion


def record(t, entry=1):
    return dict(seconds=t, entry=entry, player=dict(eyes=[400, 200, 70], yaw=90), unitsPerMeter=100,
                people=[dict(id='private1', name='private2', role='speaker', at=[400, 400, 0],
                             face={'toYouDeg': 8}, gameLook={'target': 'Shepard'}),
                        dict(id='private3', name='Shepard', role='listener', shepard=True, at=[400, 200, 0])])


class SceneJudgeTests(unittest.TestCase):
    def test_cut_pairs_and_missing_measurements(self):
        import scene_cut
        def tick(t, left, right, drive='false'):
            return (f'cut probe: scene 1 cut 2 ms {500+t} elapsed {t} gap 0.2 left {left} right {right} '
                    f'age 0.01 ready true drive {drive}')
        report, = scene_cut.read([tick(0, 21, 21), tick(45, -1, 3), tick(80, .1, .3, 'true'), tick(400, .8, .8)])
        self.assertEqual(report['driveMs'], 80)
        self.assertEqual(report['lastLargeOffsetMs'], 45)
        self.assertEqual(report['peakGrip40to400M'], .3)
        self.assertEqual(report['measuredPairs'], 1)
        self.assertIsNone(scene_cut.read([tick(0, -1, -1)])[0]['driveMs'])

    def test_motion_uses_exact_scene_and_line_clock(self):
        actor = dict(scene=2, name='Actor', tag='npc',
                     rows=[[t, 3, 4, 5, z, z+30, 7, 0] for t, z in [(-1, 80), (-.9, 70), (-.8, 60)]])
        event = dict(scene=2, who='Actor', what='pose-jump', entry=7, t=-.9, detail='head 10 cm')
        trail = dict(columns=['t','x','y','z','pelvisZ','headZ','entry','cut'], poseBlend=True,
                     people=[dict(actor, scene=1), actor], lines=[dict(scene=2, t=-1, entry=7)],
                     events=[event, dict(event, scene=1), dict(event, t=-1.2)])

        def evaluate():
            return motion.compare(trail, 2, 7, 'NPC', [(0, 80), (.2, 60)])

        result = evaluate()
        self.assertEqual(result['pelvisMaeCm'], 0)
        self.assertEqual(result['fastestPelvis']['cmPerS'], -100)
        self.assertEqual(motion.fastest_vertical([(0, 0), (.2, 5), (.3, 1)])['cmPerS'], -40)
        self.assertEqual([e['t'] for e in result['jumps']], [.1])
        actor['rows'][1][-1] = 1
        with self.assertRaises(ValueError):
            evaluate()
        actor['rows'][1][-1] = 0
        trail['people'].append(dict(actor, name='Double'))
        with self.assertRaises(ValueError):
            evaluate()

    def test_motion_clip_rejects_ambiguous_and_retimed_tracks(self):
        key = dict(t=0, transSet='Set', trans='Move', weight=1, rate=1)
        anim = dict(kind='anim', game='LE2', set='Set', seq='Move', rotationOnly=False,
                    rateScale=1, fps=30, frames=5, step=3, pelvis=[0,0,90,0,0,65,0,0,50])
        rows = [dict(kind='conversation', game='LE2', name='scene', entries=[dict(exportId=1)]),
                dict(kind='line', game='LE2', conversation='scene', node=1,
                     gestures=[dict(actor='NPC', keys=[key])]), anim]
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)/'poses'

            def match():
                path.write_text(''.join(json.dumps(row)+'\n' for row in rows))
                return motion.transition(path, 'LE2', 'scene', 0, 'npc')

            self.assertEqual(match()['curve'][-1], (4/30, 50))
            key['rate'] = 2
            with self.assertRaises(ValueError):
                match()
            key['rate'] = 1
            rows.append(anim)
            with self.assertRaises(ValueError):
                match()

    def test_continuity_requires_same_actor_entry_and_distinct_plays(self):
        a, b, c = record(1, 0), record(2, 1), record(3, 1)
        for st in (a, b, c):
            st['people'][0]['inSight'] = True
            st['cut'] = 1
        b['motion'] = c['motion'] = dict(poseJumps=1, poseJumpWho='private1',
                                         poseJumpAtS=2, poseJumpWhat='yaw 40 deg')
        c['people'][0]['hidden'] = True
        frames = [dict(stage=0)] * 3
        stages = [dict(subject='private1', match='entry', role='speaker', cues=['authored_facing'])]

        def flags():
            return j.view.continuity([a, b, c], frames, stages)

        events = flags()
        self.assertEqual([e['kind'] for e in events], ['turn', 'hidden'])
        self.assertEqual(events[0]['cues'], ['authored_facing'])
        self.assertFalse(events[1]['cues'])
        play = dict(source='a', game='LE3', conversation='example', continuity=events)
        self.assertFalse(corpus.recurring([play, play, dict(play, source='b', game='LE2')]))
        second = dict(play, source='b', continuity=[dict(events[0], seconds=5, cues=[]),
                                                   dict(events[1], entry=2)])
        result = corpus.recurring([play, second])
        self.assertEqual(len(result), 1)
        self.assertFalse(result[0]['commonCues'])
        b['motion']['poseJumpAtS'] = 1.5
        self.assertFalse(flags()[0]['cues'])
        self.assertFalse(flags()[0]['comparable'])
        a['entry'] = 1
        self.assertEqual(flags()[0]['timing'], 'bracketed')
        self.assertTrue(flags()[0]['comparable'])
        self.assertFalse(flags()[0]['cues'])
        a['people'][0]['role'] = 'listener'
        self.assertFalse(flags()[0]['comparable'])
        c['cut'] = 2
        self.assertEqual(len(flags()), 1)
        c['cut'] = 1
        c['seconds'] = 8
        self.assertIsNone(flags()[1]['before'])
        self.assertFalse(flags()[1]['comparable'])

    def test_bystander_transition_is_an_identity_gap(self):
        a, b = record(1), record(2)
        actor = a['people'][0]
        actor['inSight'] = True
        b['people'].pop(0)
        b['others'] = [dict(name=actor['name'], at=actor['at'])]

        def events():
            return j.view.continuity([a, b], [dict(stage=0)] * 2, [{}])

        self.assertEqual(events()[0]['kind'], 'identity_gap')
        b['others'].append(dict(b['others'][0]))
        self.assertEqual(events()[0]['kind'], 'missing')
        b['others'].pop()
        b['others'][0]['at'] = [1, 2, 3]
        self.assertEqual(events()[0]['kind'], 'missing')
        b['others'][0].update(id=actor['id'], name='New subtitle')
        self.assertFalse(events())

    def test_repeated_player_mark(self):
        rows = [record(2*t, entry=e) for t, e in enumerate([0, 1, 1, 1, 1, 2])]
        for i, st in enumerate(rows):
            st['player'].update(boundary=[400, 200, 0], sceneWants=[400, 200, -85] if i else None)
            st['people'][0].update(head=[510, 300, 70], at=[510, 300, 0], yaw=-135, walks=False, owner=True)
            st['people'][1]['yaw'] = 179 if i == 0 else -179
            if i in (3, 4):
                st['people'][0]['role'], st['people'][1]['role'] = 'listener', 'speaker'
        rows[4]['people'][0]['gameLook'] = dict(target='Other')
        empty = dict(export=1, speaker=-1, listener=-2, cues=[], placements=[], gestures=[])
        key = dict(t=0, actor='Player', node='mark', yaw=15)
        reply = dict(index=7, next=[2], track=dict(empty, placements=[dict(key)]))
        entry = dict(empty, placements=[key], replies=[reply])
        lines = {0: empty, 1: entry, 2: empty}

        def check():
            return j.position.optimize(rows, lines, j.view.evaluate(rows, lines))

        result = check()
        self.assertTrue(result['marks']['repeatedSetup'])
        self.assertEqual(result['marks']['events'][1]['replyIndex'], 7)
        self.assertEqual(result['outcome'], 'investigate')
        self.assertEqual(result['tested'], 24)
        for obj, field, value in [(key, 't', .1), (key, 'yaw', 30), (key, 'node', 'second'),
                                  (rows[2]['people'][1], 'at', [450, 200, 0]),
                                  (rows[2]['people'][1], 'yaw', 110),
                                  (rows[1]['player'], 'sceneWants', [450, 200, -85]),
                                  (rows[3]['player'], 'boundary', [450, 200, 0]),
                                  (rows[5], 'seconds', 14), (rows[0]['player'], 'sceneWants', [400, 200, -85]),
                                  (entry, 'replies', [reply, dict(reply, index=8)])]:
            old, obj[field] = obj[field], value
            self.assertFalse(check()['marks']['repeatedSetup'], field)
            self.assertIsNone(check()['best'], field)
            obj[field] = old
        rows[1]['staged'] = True
        self.assertIsNone(check()['best'])

    def test_character_corpus_keeps_ambiguous_actors_separate(self):
        st = record(1)
        st['_file'] = 'example'
        actor = st['people'][0]
        actor.update(id='Pawn_Example_13', name='Example', hidden=True)
        st['people'].append(dict(actor, role='bystander', hidden=False))
        result = corpus.observed([st], {'pawn_example'})
        self.assertEqual(result['counts'], {'ambiguous': 1, 'hiddenSpeaker': 1})
        self.assertFalse(result['framing'])
        self.assertFalse(corpus.actor_match(dict(name='Example_Father', id='Pawn_Example_Other_2'),
                                            {'example', 'pawn_example'}))

    def test_speaker_coverage_excludes_replies_duplicates_and_unmatched_entries(self):
        records = [record(i, entry=e) for i, e in enumerate([0, 0, 1, 2, 3])]
        records[0]['_file'] = 'example'
        records[2]['people'][0]['role'] = 'listener'
        records[3]['people'].append(dict(records[3]['people'][0]))
        play = corpus.observed(records, {'private2'})
        self.assertEqual(play['entries'], [0, 1, 3])
        self.assertEqual(corpus.coverage(dict(speakers=[0, 1, 2], plays=[play, play])),
                         dict(covered=[0], missing=[1, 2], unmatched=[3]))

    def test_owner_evidence_stays_local_to_the_scene(self):
        st = record(0)
        st['_file'] = 'sample'
        actor = st['people'][0]
        actor.update(owner=True, start=[1, 2, 3])
        row = dict(ownerEntries=[1], ownerId=actor['id'], ownerAt=[1, 2, 3.3])
        play = corpus.observed([st], {'example'}, row)
        self.assertEqual(play['ownerOnly'], [1])
        self.assertEqual(play['counts'], {'noAlias': 1})
        self.assertFalse(play['speaking'])
        for change in [dict(ownerEntries=[2]), dict(ownerId='other'), dict(ownerAt=[0, 5, 0])]:
            self.assertFalse(corpus.owner_speaking(st, dict(row, **change)))
        st['people'][1]['owner'] = True
        self.assertFalse(corpus.owner_speaking(st, row))

    def test_corpus_requires_explicit_speaker_binding(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            scan = root/'scan'
            scan.mkdir()
            items = [dict(kind='conversation', name=n, speakers=['other', 'example'], replies=[],
                          entries=[dict(speaker=slot, listener=-2)]) for n, slot in
                     [('a', 1), ('b', 0), ('c', -1), ('d', -1)]]
            items.append(dict(kind='summary', conversations=4))
            (root/'poses').write_text(''.join(json.dumps(dict(r, game='LE2'))+'\n' for r in items))
            (scan/'starts.jsonl').write_text(''.join(json.dumps(dict(kind='start', game='LE2', conv=n, ownerTag=t))+'\n'
                                                      for n, t in [('c','example'),('d','example'),('d','other')]))
            rows, _ = corpus.inventory('LE2', root/'poses', scan, {'example'}, set(), set())
            self.assertEqual([rows[k]['evidence'] for k in 'abcd'], ['speaker','binding','speaker','binding'])

    def test_position_search(self):
        rows = [record(t) for t in (0, 2, 4, 6)]
        for st in rows:
            st['people'][0].update(head=[510, 300, 70], at=[510, 300, 0], yaw=-135, walks=True, owner=False)
        line = dict(speaker=0, listener=-2, export=3, cues=[], placements=[], gestures=[])

        def search():
            before = json.dumps(rows)
            report = j.view.evaluate(rows, {1: line})
            opt = j.position.optimize(rows, {1: line}, report)
            self.assertEqual(json.dumps(rows), before)
            self.assertTrue(all('candidate' in r['alternatives'] for r in report['frames']) == bool(opt['preview']))
            return opt

        result = search()
        self.assertEqual(result['tested'], 48)
        self.assertEqual(result['outcome'], 'investigate')
        self.assertEqual(result['best']['gained'], 3)
        self.assertGreaterEqual(result['best']['nearestM'], .95)
        self.assertEqual(search(), result)
        self.assertTrue(any(c['actor'] and not c['constraints'] for c in result['candidates']))
        for st in rows:
            st['people'][0]['walks'] = False
        line['placements'] = [dict(actor='Player', t=0, node='Node1', yaw=5)]
        locked = search()
        self.assertIsNone(locked['best'])
        self.assertIn('authored_player_mark', locked['preview']['constraints'])
        self.assertIn('fixed_actor', locked['blocked'][1]['reasons'])
        rows[-1]['authored'] = dict(kept=True)
        self.assertIn('kept_formation', search()['preview']['constraints'])
        rows[-1]['people'][0]['head'] = None
        self.assertEqual(search()['tested'], 0)

    def test_position_guardrails(self):
        p = j.position
        self.assertEqual(p.personal_space([{'a': (-2, 1)}, {'a': (2, 1)}], None, (0, .4)), 1)
        self.assertIsNone(p.personal_space([{'a': (-2, 1)}, {'a': (2, 1)}], None, (0, -.4)))
        self.assertEqual(p.losses(dict(state='framed'), dict(state='clipped')), 'lost_subject')
        self.assertEqual(p.losses(dict(state='behind', targetState='framed'),
                                  dict(state='framed', targetState='overlap')), 'lost_target')
        rows = [record(t) for t in (0, 2, 4, 6)]
        for i, st in enumerate(rows):
            st['people'][0].update(head=[510, 300, 70], at=[510, 300, 0], owner=True, yaw=-130, walks=True)
            st['cut'] = i
        line = dict(speaker=-1, listener=-2, export=3, cues=[], placements=[], gestures=[])
        result = j.position.optimize(rows, {1: line}, j.view.evaluate(rows, {1: line}))
        self.assertIsNone(result['preview'])
        self.assertIn('no_sustained_gain', result['rejected'])
        for st in rows:
            st['cut'] = 0
        # A shift that only works for the nominal field must not qualify.
        report = j.view.evaluate(rows, {1: line})
        narrow = {55: [j.view.frame(st, st['people'][0], 55) for st in rows]}
        result = j.position.evaluate_candidate(rows, report, None, (.4, 0), narrow)
        self.assertEqual(result['veto'], 'sensitive_gain')

    def test_perspective_depth_scale_and_height(self):
        v = j.view
        st = record(3)
        actor = st['people'][0]
        actor['head'] = [400, 400, 70]
        center = v.frame(st, actor, 90)
        self.assertEqual(center['cast'][0]['box'][:2], [.5, .5])
        self.assertEqual(center['distanceM'], 2)
        self.assertEqual(v.sight_limit('LE3', dict(center['cast'][0], distance=13)), 'range')
        self.assertEqual(v.sight_limit('LE3', dict(center['cast'][0], right=1.5)), 'horizontal')
        self.assertEqual(v.sight_limit('LE2', dict(center['cast'][0], up=.9)), 'vertical')
        self.assertEqual(v.sight_limit('LE1', dict(center['cast'][0], up=.9)), 'unexplained')
        other = dict(name='observer', role='bystander', head=[400, 500, 70], at=[400, 500, 0])
        st['people'].append(other)
        actor['gameLook']['target'] = 'observer'
        self.assertEqual(v.frame(st, actor, 90)['targetState'], 'overlap')
        duplicate = dict(other, id='other2')
        st['people'].append(duplicate)
        self.assertEqual(v.frame(st, actor, 90)['targetState'], 'unknown')
        st['people'].pop()
        self.assertEqual(v.frame(st, actor, 90)['state'], 'framed')
        other['head'] = [400, 300, 70]
        self.assertEqual(v.frame(st, actor, 90)['blocker'], 'observer')
        other['head'][2] = 20
        self.assertEqual(v.frame(st, actor, 90)['state'], 'framed')
        other['hidden'] = True
        st['unitsPerMeter'] = 50
        self.assertEqual(v.frame(st, actor, 90)['distanceM'], 4)
        actor['head'] = [160, 400, 70]
        self.assertEqual(v.frame(st, actor, 90)['state'], 'off_frame')
        self.assertEqual(v.frame(st, actor, 120)['state'], 'framed')
        actor['head'] = [400, 100, 70]
        self.assertEqual(v.frame(st, actor, 90)['state'], 'behind')
        actor['head'] = None
        self.assertEqual(v.frame(st, actor, 90)['state'], 'unknown')
        st['player']['eyes'] = None
        self.assertEqual(v.frame(st, actor, 90)['state'], 'unknown')

    def test_view_stages_and_offsets(self):
        rows = [record(t) for t in (0, 2, 4, 6, 8, 10, 12, 18)]
        for st in rows:
            st['people'][0].update(at=[460, 250, 0], head=[460, 250, 70])
            st['cut'] = int(st['seconds'] >= 6)
        rows[4]['people'][0]['gameLook']['target'] = 'other'
        rows[4]['people'][0]['inSight'] = True
        rows[5]['people'][0]['role'], rows[5]['people'][1]['role'] = 'listener', 'speaker'
        rows[-1]['player'].update(yaw=-90, turnedDeg=-180)
        before = json.dumps(rows)
        result = j.view.evaluate(rows, {})
        self.assertEqual(json.dumps(rows), before)
        self.assertEqual([s['first'] for s in result['stages']], [0, 3, 4, 5, 6, 7])
        self.assertEqual(result['stages'][0]['repeat'], ['off_frame'])
        self.assertEqual(result['stages'][3]['role'], 'listener')
        self.assertEqual(result['frames'][-1]['unturned'], 'off_frame')
        self.assertEqual(result['frames'][-1]['state'], 'behind')
        self.assertEqual(result['sightComparison']['record_only'], 1)
        self.assertEqual(result['sightComparison']['unrated'], 7)
        self.assertGreater(result['scores']['left']['gained'], 0)
        self.assertLess(result['scores']['left']['nearestM'], result['scores']['state']['nearestM'])
        self.assertEqual(result['frames'][0]['alternatives']['left']['state'], 'framed')
        with tempfile.TemporaryDirectory() as d:
            page = j.view.render(Path(d)/'test.html', dict(result, source='</script>', conversation='example'))
            self.assertNotIn('"</script>"', page.read_text(encoding='utf8'))

    def test_routing_and_incremental_cache(self):
        beats = j.extract([record(1), record(2), record(3, 2), record(4, 2)])
        for b in beats:
            b['samples'][0][6] = True
        lines = {i: dict(export=100+i, speaker=-1, listener=-2, cues=['performance'])
                 for i in [1, 2]}
        plan = j.plan_routes(beats, [1, 2], lines)
        self.assertEqual([r['route'] for r in plan], ['calibration_only']*2)
        self.assertEqual(j.review_indices(plan, 'gpt-6-luna', [{}, {}], False), [])
        self.assertEqual(j.review_indices(plan, 'gpt-6-luna', [{}, {}], True), [0, 1])
        votes = [{'gpt-6-luna': dict(label=v)} for v in ('aligned', 'unknown')]
        self.assertEqual(j.review_indices(plan, 'gpt-6.1-terra', votes, False), [])
        self.assertEqual(j.review_indices(plan, 'gpt-6.1-terra', votes, True), [1])
        fake = dict(rows=[dict(id=0, first=0, last=1, label='aligned', reason='face_tracks')],
                    input=500, output=120, model='gpt-6-luna')
        with tempfile.TemporaryDirectory() as d, patch.object(j, 'request', return_value=fake) as send:
            def run():
                for b, intent in zip(beats, plan):
                    j.evaluate([j.isolated(b, intent)], 'gpt-6-luna', Path(d), .01)
            run()
            self.assertEqual(send.call_count, 1)  # same evidence at different times
            beats[0]['samples'][0][4] += 1
            run()
            run()
            self.assertEqual(send.call_count, 2)
            self.assertNotIn(b'private', send.call_args.args[0])
        self.assertEqual(j.plan_routes(beats, [1, 2], {})[0]['route'], 'collect')
        beats[0]['samples'][1][4] = None
        self.assertEqual(j.plan_routes(beats, [1, 2], lines)[0]['route'], 'collect')

    def test_scoped_cues(self):
        d = j.director
        line = d.describe(dict(facings=[dict(actor='Other', keys=[dict(t=0, ori=90, apply=True)])],
                               gestures=[dict(actor='Speaker', keys=[dict(t=4, gesture='act')]),
                                         dict(actor='Player', keys=[dict(t=6, gesture='2p_act')])]), {})
        line.update(speaker=0, speakers=['Main', 'Other'])
        def cues(latest):
            return d.speaker_window(line, [dict(lineUpperS=latest, owner=False)])['cues']
        self.assertEqual(cues(3), [])
        self.assertEqual(cues(4), ['performance'])
        self.assertIn('paired_animation', cues(None))
        line['placements'][0]['actor'] = 'Main'
        self.assertIn('authored_facing', cues(3))
        line['placements'][0]['actor'] = 'Unknown'
        self.assertIn('authored_facing', cues(3))
        geometry = []
        j.extract([record(1), record(2, 2), record(3, 2), record(8, 3)], geometry=geometry)
        self.assertEqual([f['lineUpperS'] for g in geometry for f in g], [None, 1, 2, None])

    def test_reply_resolution_needs_unique_edge(self):
        b = dict(actor=1, peer=0, role='listener')
        d = j.director
        reply = dict(index=2, export=9, next=[3], track=dict(cues=['performance']))
        line = dict(replies=[reply], cues=['shot_change'])
        self.assertEqual(d.classify(b, 0, {0: line})['match'], 'reply_unidentified')
        self.assertEqual(d.classify(b, 0, {0: line}, 3)['cues'], ['performance'])
        line['replies'].append(dict(reply, index=4))
        self.assertEqual(d.classify(b, 0, {0: line}, 3)['match'], 'reply_unidentified')

    def test_tracks_and_stage(self):
        d = j.director
        def track(actor):
            return dict(actor=actor, keys=[dict(t=1, gesture='Move', gestureSet='Actors')])
        line = dict(length=3, cuts=[0, 1], cameras=[dict(cam='CAM', t=0), dict(t=2, disabled=True)],
                    gestures=[track('A'), dict(track('B'), disabled=True)],
                    facings=[dict(actor='B', keys=[dict(t=1, node='Node2')])])
        stage = dict(cam=dict(at=[0, 0, 0], yaw=90), node2=dict(at=[0, 50, 0]))
        r = d.describe(line, stage, {('actors', 'move'): 55})
        self.assertEqual(len(r['shots']), 2)
        self.assertEqual(r['cameras'][0]['nearestAxis'], [(0, 'node2')])
        self.assertNotIn('travel_with_placement', r['cues'])
        line['facings'][0]['actor'] = 'A'
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp)/'tracks.jsonl'
            items = [dict(links='x'*80, kind='anim', set='Actors', seq='Move', pelvis=[0, 0, 0, 55, 0, 0]),
                     dict(kind='conversation', name='Example', entries=[dict(exportId=7)]),
                     dict(line, kind='line', conversation='Example', node=7)]
            src.write_text(''.join(json.dumps(i)+'\n' for i in items))
            info = d.authored('BioConversation Example', [src], [])
            self.assertIn('travel_with_placement', info[0]['cues'])
            self.assertNotIn('at', info[0]['cameras'][0])

    def test_local_findings_and_sampling(self):
        beats, labels = j.controls()
        line = dict(speaker=-1, listener=-2, export=10, cues=['performance'])
        plan = j.plan_routes(beats, [1]*len(beats), {1: line})
        self.assertEqual(j.review_indices(plan, 'gpt-6-luna', [{} for _ in beats], False), [])
        self.assertEqual(plan[labels.index('diverted')]['route'], 'local_finding')
        sampled = j.plan_routes(beats, [1]*len(beats), {1: line}, 100)
        self.assertEqual(sampled[labels.index('aligned')]['route'], 'sample')
        self.assertIn(labels.index('aligned'), j.review_indices(sampled, 'gpt-6-luna', [{} for _ in beats], False))
        self.assertEqual(sampled[labels.index('unknown')]['route'], 'collect')

    def test_no_identifiers_or_answers(self):
        b = j.extract([record(1)])[0]
        self.assertEqual(b['samples'][0][1:4], [2, 0, -.7])
        request = json.loads(j.payload('gpt-6-luna', [b]))
        self.assertFalse(request['store'])
        for word in ('private', 'Shepard', 'aligned', 'expected'):
            self.assertNotIn(word, request['input'])

    def test_split(self):
        missing = record(3)
        missing['people'][1]['hidden'] = True
        beats = j.extract([record(1), record(2), missing, record(4), record(5, 2), record(9, 2)])
        self.assertEqual([len(b['samples']) for b in beats], [2, 1, 1, 1])

    def test_no_inferred_gaze_from_invalid_pose(self):
        r = record(1)
        r['people'][0]['head'] = [400, 400, -80]
        self.assertEqual(j.extract([r]), [])
        rows = [record(t) for t in range(5)]
        for row in rows:
            row['people'][0]['face']['toYouDeg'] = 90
        self.assertEqual(j.extract(rows), [])

    def test_controls_and_conflicts(self):
        beats, labels = j.controls()
        self.assertEqual([j.local(b) for b in beats], list(labels))
        b = beats[labels.index('diverted')]
        vote = dict(label='diverted', first=0, last=3, reason='sustained_offset')
        self.assertEqual(j.reconcile(b, [vote]), 'diverted')
        self.assertEqual(j.reconcile(b, [dict(vote, first=1)]), 'review')
        self.assertEqual(j.reconcile(b, [vote, dict(vote, label='aligned')]), 'review')
        self.assertEqual(j.reconcile(beats[labels.index('unknown')], [vote]), 'review')

    def test_invalid_citations(self):
        beats = j.extract([record(1)])
        row = dict(id=0, first=0, last=0, label='aligned', reason='face_tracks')
        for rows in ([], [dict(row, id=2)], [dict(row, last=1)], [dict(row, first=-1)]):
            with self.assertRaises(ValueError):
                j.validate(rows, beats)

    def test_sustained_window_and_recovery(self):
        b = j.extract([record(t) for t in (0, 1, 3, 6, 7)])[0]
        for sample in b['samples'][1:4]:
            sample[4] = 75
        self.assertEqual(j.decide(b), dict(label='diverted', reason='sustained_offset', first=1, last=3))
        b['samples'][3][0] = 5.99
        self.assertEqual(j.local(b), 'aligned')
        b['samples'][3][0] = 6.01
        self.assertEqual(j.decide(b)['reason'], 'discontinuous')
        b['samples'][3][0] = 6
        b['samples'][1][5] = 9
        self.assertEqual(j.decide(b)['reason'], 'target_change')

    def test_replay_and_tampering(self):
        beats, _ = j.controls()
        with tempfile.TemporaryDirectory() as d:
            empty = j.write_decisions(Path(d), [])
            self.assertEqual(json.loads(empty.read_text())['status'], 'insufficient_evidence')
            first = j.write_decisions(Path(d), beats)
            self.assertEqual(first, j.write_decisions(Path(d), json.loads(json.dumps(beats))))
            first.write_text('corrupt')
            with self.assertRaises(ValueError):
                j.write_decisions(Path(d), beats)

    def test_votes_cannot_change_decision(self):
        beats = j.extract([record(1)])
        offline = j.summarize(beats, [{}])[0]
        challenged = j.summarize(beats, [{'judge': dict(label='protect')}])[0]
        self.assertEqual(challenged['decision'], offline['decision'])
        self.assertEqual(challenged['advisory'], 'review')

    def test_effort_and_budget(self):
        beats, _ = j.controls()
        normal = json.loads(j.payload('gpt-6-luna', beats))
        high = json.loads(j.payload('gpt-6-luna', beats, 'high'))
        self.assertEqual(high['input'], normal['input'])
        self.assertEqual(high['reasoning'], {'effort': 'high'})
        with tempfile.TemporaryDirectory() as d, patch.object(j, 'request') as send:
            with self.assertRaises(SystemExit):
                j.evaluate(beats, 'gpt-6-luna', Path(d), .003, 'high')
            send.assert_not_called()

    def test_offline_file_survives_failed_judge(self):
        with tempfile.TemporaryDirectory() as d, patch.object(j, 'request', side_effect=SystemExit), \
                patch.object(j.sys, 'argv', ['judge', '--out', d, '--model', 'gpt-6-luna', '--budget-usd', '.01']):
            with self.assertRaises(SystemExit):
                j.main()
            result = json.loads(next(Path(d).glob('*.decisions.json')).read_text())
            self.assertEqual(len(result['timeline']), 8)

    def test_offline_budget_and_cache(self):
        b = j.extract([record(1)])
        fake = dict(rows=[dict(id=0, first=0, last=0, label='aligned', reason='face_tracks')],
                    input=500, output=120, model='gpt-6-luna')
        with tempfile.TemporaryDirectory() as d, patch.object(j, 'request', return_value=fake) as send:
            with self.assertRaises(SystemExit):
                j.evaluate(b, 'gpt-6-luna', Path(d), 0)
            send.assert_not_called()
            self.assertGreater(j.evaluate(b, 'gpt-6-luna', Path(d), .02)[1], 0)
            self.assertEqual(j.evaluate(b, 'gpt-6-luna', Path(d), 0)[1], 0)
            with self.assertRaises(SystemExit):
                j.evaluate(b, 'gpt-6.1-terra', Path(d), 0)
            send.assert_called_once()


if __name__ == '__main__':
    unittest.main()
