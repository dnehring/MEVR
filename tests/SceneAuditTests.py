# SPDX-License-Identifier: MIT
"""Tests for tools/scene_audit.py (the rules over first-person scenes' stance records, research/69 "Auditing scenes by
rule"), over synthetic records (no game data). Run: python -I tests/SceneAuditTests.py (ctest mevr-scene-audit)."""
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_audit', os.path.join(HERE, '..', 'tools', 'scene_audit.py'))
sa = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sa)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


def person(name, at, face_to_you, target='Shepard', role='speaker', squad=False, head_z=170.0):
    return {'name': name, 'at': [at[0], at[1], 0.0], 'head': [at[0], at[1], head_z], 'yaw': 180.0, 'role': role, 'squad': squad,
            'shepard': False, 'hidden': False, 'face': {'yaw': 180.0, 'toYouDeg': face_to_you, 'toShepardDeg': face_to_you},
            'gameLook': {'target': target, 'rank': 99999, 'aim': None}}


def record(t, tag, gap, people, yaw=0.0, eyes=(0.0, 0.0, 160.0), detached=False, opening='walk in', staged=False, walk=None,
           conversation='test_dlg', number=1, turned=0.0):
    shep = {'name': 'Shepard', 'at': [eyes[0] - gap * 100, eyes[1], 0.0], 'head': [eyes[0] - gap * 100, eyes[1], 165.0],
            'yaw': yaw, 'shepard': True, 'hidden': False, 'role': 'listener'}
    return {'conversation': conversation, 'number': number, 'tag': tag, 'seconds': t, 'opening': opening, 'staged': staged,
            '_file': f'2026-11-12_20-00-{int(t):02d}-{int((t % 1) * 1000):03d}-{number}-{conversation}-{tag}.json',
            'player': {'at': [eyes[0] + 43, eyes[1], eyes[2] + 18], 'yaw': yaw, 'eyes': list(eyes), 'bodyFromEyesM': gap,
                       'detached': detached, 'turnedDeg': turned},
            'people': [shep] + people, 'walkAlong': walk}


def rules(records):
    return {f['rule'] for f in sa.findings(records)}


# A clean scene: Shepard under the eyes, the speaker 1.5 m ahead looking at the player.
ahead = lambda off: person('Chorban', (150.0, 0.0), off)
clean = [record(0.0, 'begin', 0.08, [ahead(10)]), record(2.0, 'opening', 0.08, [ahead(8)]), record(5.0, 'line-3', 0.07, [ahead(12)])]
check(rules(clean) == set(), f'a clean scene has no findings: {rules(clean)}')

# The cut that put the eyes 0.35 m behind his head: eyes-off-body once settled (twice or more), not in the first 1.5 s.
cut = [record(0.0, 'begin', 0.9, [ahead(10)], opening='cut'), record(0.6, 'after-dip', 0.36, [ahead(10)], opening='cut'),
       record(2.5, 'opening', 0.35, [ahead(10)], opening='cut'), record(6.0, 'line-1', 0.35, [ahead(10)], opening='cut')]
check('eyes-off-body' in rules(cut), 'a lasting gap after a cut is eyes-off-body')
check('eyes-off-body' not in rules(cut[:3]), 'one settled record is not enough')
# The record written on a cut (its counter changed) is the teleport's tick under the dip: its gap is not judged (Liara at the
# Afterlife, 2026-12-04: 2.8 m for that one record). The same gap a record later is.
liara = [dict(record(t, tag, gap, [ahead(10)]), cut=c) for t, tag, gap, c in
         ((0.0, 'begin', 0.1, 1), (2.0, 'opening', 0.1, 1), (6.6, 'line', 0.52, 1), (7.7, 'moved', 2.79, 2), (8.1, 'after-dip', 0.14, 2))]
check('eyes-off-body' not in rules(liara), 'the gap in the record written on a cut is not judged')
check('eyes-off-body' in rules(liara[:3] + [dict(liara[3], cut=1)]), 'the same gap without the cut is')

# A look on Shepard's body while it stands half a metre away (the stand-in did not take it); not in a view's own walk start.
look = [record(0.0, 'begin', 0.7, [ahead(10)]), record(2.0, 'opening', 0.7, [ahead(10)])]
check('look-at-body' in rules(look), 'a look on the body 0.7 m away is look-at-body')
taken = [record(0.0, 'begin', 3.7, [person('Girard', (150.0, 0.0), 10, target='you')], detached=True),
         record(2.0, 'opening', 3.7, [person('Girard', (150.0, 0.0), 12, target='you')], detached=True)]
check('look-at-body' not in rules(taken), 'a look the stand-in took is no finding')
# A stale head readout (Tali's return's moment-end record: Shepard's head bone 178 m from his own pawn, the mesh shown that tick):
# no gap, no look on the body measured from it.
stale = [record(0.0, 'begin', 0.7, [ahead(10)]), record(2.0, 'opening', 0.7, [ahead(10)])]
for st in stale:
    st['player']['bodyFromEyesM'] = 178.3
    st['people'][0]['head'] = [st['people'][0]['at'][0] + 17246.0, st['people'][0]['at'][1] + 4838.0, -24110.0]
check('look-at-body' not in rules(stale) and 'eyes-off-body' not in rules(stale), 'a stale head readout is not judged')

# A face meant for the player 50 degrees off, twice running: face-off-you; once: nothing; a hanar's constant 90: nothing.
off = [record(0.0, 'begin', 0.08, [ahead(10)]), record(2.0, 'opening', 0.08, [ahead(50)]), record(4.0, 'line-1', 0.08, [ahead(52)])]
check('face-off-you' in rules(off), 'a face 50 deg off twice running is face-off-you')
check('face-off-you' not in rules(off[:2]), 'once is not enough')
hanar = [record(t, tag, 0.07, [person('Opold', (150.0, 0.0), 90)]) for t, tag in ((0.0, 'begin'), (2.0, 'opening'), (4.0, 'line'), (6.0, 'end'))]
check('face-off-you' not in rules(hanar), "a hanar's head axis (90 deg throughout) is no finding")
# A face 283 m from the eyes is in no exchange with the player (the Illusive Man's pawn in his own set, the player before his
# hologram: profre_illusive_d, 2026-12-04): FACE_REACH_UNITS.
remote = [dict(r, people=[dict(p, at=[28300.0, 0.0, 0.0]) for p in r['people']]) for r in off]
check('face-off-you' not in rules(remote), 'a face past the face-to-face reach owes no look')
staged_off = [dict(r, staged=True) for r in off]
check(next(f for f in sa.findings(staged_off) if f['rule'] == 'face-off-you')['severity'] == 1, "a staged scene's own facing is minor")

# Faces judged per look (research/110 section 13): with the records' `looks` (the live audit's, cw::LookAuditSample) a turn is
# judged by whether and when it arrives, not by where a record caught it (Miranda in Lazarus read 38 or 75 deg by the staging).
def with_looks(records, *looks):
    return [dict(r, looks={'judged': len(looks), 'list': list(looks)}) for r in records]


def a_look(verdict, who='Chorban', **kw):
    return dict({'who': who, 'startS': 2.0, 'durationS': 3.0, 'fromDeg': 75, 'allowedS': 1.7, 'settleS': 0.8, 'nearestDeg': 5,
                 'driftS': 0.0, 'driftMaxDeg': 0, 'open': False, 'verdict': verdict}, **kw)


check('face-off-you' not in rules(with_looks(off, a_look('settled'))), 'records caught a turn that arrived in time: no finding')
never = with_looks(clean, a_look('off', settleS=-1.0, nearestDeg=75))
check('face-off-you' in rules(never), 'a look that never reached the eyes is face-off-you')
check('never turned toward the player (0% of its turn' in next(f for f in sa.findings(never) if f['rule'] == 'face-off-you')['detail'],
      'told as never turning')
away = with_looks(clean, a_look('off', settleS=-1.0, nearestDeg=40, awayS=1.5))
check('past 35 deg for 1.5 s' in next(f for f in sa.findings(away) if f['rule'] == 'face-off-you')['detail'], 'told as staying away')
check('face-off-you' in rules(with_looks(clean, a_look('drifted', driftS=5.4, driftMaxDeg=55))), 'a face that turned off the eyes')
# Gaze aversion (the owner, 2026-12-04: not too wild): on the eyes, then turned away by the person's own performance for less than
# AVERSION_S (Benezia's 4.4 s, Girard's 3.3 s, Joker back at his console 2.4 s): no finding, though older records call it drifted.
check('face-off-you' not in rules(with_looks(clean, a_look('drifted', driftS=4.4, driftMaxDeg=89))), 'gaze aversion is no finding')
late = with_looks(clean, a_look('slow', settleS=3.1))
check(rules(late) == {'face-slow'} and next(f for f in sa.findings(late) if f['rule'] == 'face-slow')['severity'] == 1,
      f'a slow turn is face-slow, minor: {rules(late)}')
check(rules(with_looks(clean, a_look('near', settleS=-1.0, nearestDeg=28), a_look('short', settleS=-1.0))) == set(),
      'near (within 35, never 20) and short looks are no finding')
check('face-off-you' not in rules(with_looks(hanar, a_look('off', who='Opold', settleS=-1.0, nearestDeg=90))),
      "a hanar's look (its head axis no face) is no finding")
# The live audit's per-look list names the pawn's id (BioPawn_2), the records name and id it: matched by either (2026-12-03: by
# name alone Opold's looks were face-off-you in every play of the ME1 set), and a finding told by the records' name.
with_id = lambda recs, name, pawn: [dict(r, people=[dict(p, id=pawn) if p['name'] == name else p for p in r['people']]) for r in recs]
check('face-off-you' not in rules(with_looks(with_id(hanar, 'Opold', 'BioPawn_2'),
                                             a_look('off', who='BioPawn_2', settleS=-1.0, nearestDeg=89, awayS=15.5))),
      "a hanar's look named by its pawn's id is no finding")
named = sa.findings(with_looks(with_id(clean, 'Chorban', 'BioPawn_7'), a_look('drifted', who='BioPawn_7', driftS=5.4, driftMaxDeg=55)))
check([f['who'] for f in named if f['rule'] == 'face-off-you'] == ['Chorban'], f'a look found by id is told by name: {named}')
# Whom a look is owed to (cw::LookOwedToPlayer's twin, the owner's 2026-12-04 caution). A bystander looking at Shepard from 95 degrees
# off its body (Jacob in Miranda's scene) can't reach the player without its body turning, which a bystander's never does: no
# finding; within a glance (40 degrees) it is judged as before.
def bystander(off_body, face):
    b = person('Jacob', (150.0, 0.0), face, role='bystander')
    b['yaw'] = 180.0 - off_body  # (the player's eyes are at the origin: 180 faces them)
    return b


far = [record(t, tag, 0.08, [ahead(10), bystander(95, 60)]) for t, tag in ((0.0, 'begin'), (2.0, 'opening'), (5.0, 'line-3'))]
check(not any(f['who'] == 'Jacob' for f in sa.findings(far)), f'a bystander past a glance owes no look: {sa.findings(far)}')
near_b = [record(t, tag, 0.08, [ahead(10), bystander(40, 60)]) for t, tag in ((0.0, 'begin'), (2.0, 'opening'), (5.0, 'line-3'))]
check(any(f['rule'] == 'face-off-you' and f['who'] == 'Jacob' for f in sa.findings(near_b)), 'a bystander within a glance does')


# A speaker held in the director's pose (the owner, 2026-12-11: Thane at his window, Samara meditating): the circle can't walk it
# (`walks` false) or, in older records, its head is a seated one's. Past a glance of its body's facing it owes no look, as a
# bystander; within it, judged as before. A speaker the circle can walk owes the look wherever the player stands.
def posed(off_body, face, walks=False, head_z=170.0):
    p = person('Samara', (150.0, 0.0), face, head_z=head_z)
    p['yaw'] = 180.0 - off_body
    if walks is not None:
        p['walks'] = walks
    return p


def plays(*people):
    return [record(t, tag, 0.08, list(people)) for t, tag in ((0.0, 'begin'), (2.0, 'opening'), (5.0, 'line-3'))]


check(not any(f['who'] == 'Samara' for f in sa.findings(plays(posed(110, 60)))), 'a held speaker past a glance owes no look')
check(any(f['rule'] == 'face-off-you' and f['who'] == 'Samara' for f in sa.findings(plays(posed(40, 60)))),
      'a held speaker within a glance does')
check(not any(f['who'] == 'Samara' for f in sa.findings(plays(posed(110, 60, walks=None, head_z=55.0)))),
      'a seated speaker in a record without `walks` is held')
check(any(f['rule'] == 'face-off-you' and f['who'] == 'Samara' for f in sa.findings(plays(posed(110, 60, walks=True)))),
      'a speaker the circle can walk owes the look wherever the player stands')
held_look = with_looks(plays(posed(110, 60)), a_look('off', who='Samara', settleS=-1.0, nearestDeg=96))
check(not any(f['who'] == 'Samara' for f in sa.findings(held_look)), "the per-look path leaves a held speaker's look past a glance")


# Udina before the Council (the owner's example): the game names the player his listener, but the staged scene faces him to the
# Council 16.5 m ahead and away from the player: his look is the Council's (no face-off-you, no speaker-behind); faced toward the
# player, it is the player's; an unstaged record without the mod's word is judged as before.
def udina(yaw):
    u = person('Udina', (150.0, 200.0), 140)
    u['yaw'] = yaw
    return u


council = person('Sparatus', (1800.0, 200.0), 170, target='', role='bystander')
hearing = lambda yaw, staged=True: [record(t, tag, 0.08, [udina(yaw), council], staged=staged)
                                    for t, tag in ((0.0, 'begin'), (2.0, 'opening'), (5.0, 'line-3'))]
check(not any(f['who'] == 'Udina' for f in sa.findings(hearing(0.0))), f"a speaker faced to the Council owes no look: {sa.findings(hearing(0.0))}")
check(sa.addresses_another(hearing(0.0)[1], hearing(0.0)[1]['people'][1]), 'Udina faced to the Council addresses another')
check(not sa.addresses_another(hearing(-125.0)[1], hearing(-125.0)[1]['people'][1]), 'faced to the player he does not')
check(not sa.addresses_another(hearing(0.0, False)[1], hearing(0.0, False)[1]['people'][1]), 'unstaged, no word of the mod: not another')
check(sa.addresses_another(hearing(-125.0)[1], dict(hearing(-125.0)[1]['people'][1], addressesAnother=True)), "the mod's word wins")
# A body on the floor (Wilson shot in Miranda's scene, ME2 2026-12-03: his head 75 units below his origin) still has a look target
# from the game; it turns nothing and is no finding: no face, no look on Shepard's body, no place in a line.
down = lambda t: person('Wilson', (150.0, 40.0), 110, role='bystander', head_z=-75.0)
dead = with_looks([record(t, tag, 0.7, [ahead(10), down(t)]) for t, tag in ((0.0, 'begin'), (2.0, 'opening'), (5.0, 'line-3'))],
                  a_look('off', who='Wilson', settleS=-1.0, fromDeg=110, nearestDeg=110))
check(not any(f['who'] == 'Wilson' for f in sa.findings(dead)), f"a body lying on the floor has no look to judge: {sa.findings(dead)}")
check(any(f['rule'] == 'look-at-body' and f['who'] == 'Chorban' for f in sa.findings(dead)), 'the standing speaker is still judged')
n_off = sa.numbers(never)
check(n_off.get('looksOff') == 1 and n_off.get('looksJudged') == 1 and 'faceOffMedianDeg' not in n_off,
      f'the numbers count looks, not the samples median: {n_off}')
check(sa.numbers(off).get('faceOffMedianDeg') == 50, 'records without looks keep the samples median')

# The staging (who stood where round the player at the end): Lazarus's squad swaps sides between plays; a staging-dependent
# regression says so, the looks' count regresses on its own.
def lazarus_run(wilson_y, verdict):
    people = [ahead(10), person('Wilson', (100.0, wilson_y), 10, role='bystander', squad=True),
              person('Jacob', (100.0, -wilson_y), 10, role='bystander', squad=True)]
    return with_looks([record(0.0, 'begin', 0.05, people), record(2.0, 'line', 0.05, people)], a_look(verdict, settleS=3.1))


base_numbers, swapped = sa.numbers(lazarus_run(170.0, 'settled')), sa.numbers(lazarus_run(-170.0, 'slow'))
check(base_numbers['staging']['Wilson'][0] == 60 and swapped['staging']['Wilson'][0] == -60, f"the bearings: {swapped['staging']}")
lines = [w for _, w in sa.compare({'LE2:laz': base_numbers}, {'LE2:laz': swapped})]
check(any('face-slow' in w and 'the staging differs' in w and 'Wilson' in w for w in lines), f'a staging note beside face-slow: {lines}')
same = [w for _, w in sa.compare({'LE2:laz': base_numbers}, {'LE2:laz': sa.numbers(lazarus_run(170.0, 'slow'))})]
check(any('face-slow' in w for w in same) and not any('staging' in w for w in same), f'the same staging: no note: {same}')
worse = sa.numbers(lazarus_run(170.0, 'off'))
check(any('never reached his eyes' in w for _, w in sa.compare({'LE2:laz': base_numbers}, {'LE2:laz': worse})), 'more looks off regress')

# Several plays of one scene (a runner's -Plays N): a baseline written from them excuses what any play showed, keeps every play's
# staging and the worst numbers; a run's plays compared one by one, a regression said once with the plays that showed it.
merged = sa.merge_plays([base_numbers, swapped])
check(merged['plays'] == 2 and merged['findings'] == ['face-slow'] and merged['findingPlays'] == {'face-slow': 1},
      f"the merged plays: {merged['findings']}, {merged.get('findingPlays')}")
check(len(merged['stagings']) == 2 and sa.merge_plays([base_numbers]) is base_numbers, 'every staging kept; one play as it is')
check(sa.compare({'LE2:laz': merged}, {'LE2:laz': [swapped, base_numbers]}) == [], "a merged baseline excuses either play's finding")
check(sa.staging_moved(merged['stagings'], swapped['staging']) == [], "a staging some baseline play had is no move")
twice = sa.compare({'LE2:laz': base_numbers}, {'LE2:laz': [swapped, worse, base_numbers]})
check(any('face-slow' in w and '(in 1 of 3 plays)' in w for _, w in twice), f'a finding with its plays: {twice}')
check(any('never reached his eyes' in w and '(in 1 of 3 plays)' in w for _, w in twice), f'a number with its plays: {twice}')
check(len([w for _, w in twice if 'face-slow' in w]) == 1, 'one line per regression, whatever the plays')
check(sa.compare({'LE2:laz': base_numbers}, {'LE2:laz': [base_numbers]}) == [], 'one play in a list: as before')

# The adaptive replay (research/114 section 9): one play is enough unless it regressed, its baseline's plays split, the scene has no
# baseline record, or (no baseline: the sweep) it found something of severity 2+; after two plays, only when they disagree.
check(sa.replay_reason([base_numbers], base_numbers) == '', 'a play like its baseline: enough')
check(sa.replay_reason([worse], base_numbers).startswith('regressed: '), f'a regression: {sa.replay_reason([worse], base_numbers)}')
check(sa.replay_reason([base_numbers], merged).startswith("the baseline's plays split on face-slow"), "a finding the baseline's plays split on")
check(sa.replay_reason([base_numbers], None) == 'not in the baseline yet', 'no record of the scene: play again')
check(sa.replay_reason([], base_numbers) == '' and sa.replay_reason([None], None) == '', 'nothing played: nothing to decide here')
heavy = dict(base_numbers, findings=['speaker-hidden'])
minor = dict(base_numbers, findings=['face-slow'])
check(sa.replay_reason([heavy], have_baseline=False) == 'found speaker-hidden', 'the sweep: a severity-2 finding calls for another play')
check(sa.replay_reason([minor], have_baseline=False) == '', 'the sweep: a minor finding does not')
check(sa.replay_reason([heavy, heavy], have_baseline=False) == '' and sa.replay_reason([heavy, minor], base_numbers) != '',
      'two plays: another only when they disagree')
check('face-slow' in sa.replay_reason([heavy, minor], have_baseline=False), 'the disagreement named')

# The speaker behind the player (he would turn round); someone in his face; a squadmate right behind.
behind = person('Zabaleta', (-150.0, 0.0), 10)
check('speaker-behind' in rules([record(0.0, 'begin', 0.08, [behind]), record(2.0, 'opening', 0.08, [behind]), record(4.0, 'line', 0.08, [behind])]),
      'a speaker behind')
turned_away = [record(t, tag, 0.08, [ahead(10)], yaw=180.0, turned=180.0) for t, tag in ((0.0, 'begin'), (2.0, 'turned-180'), (4.0, 'line'))]
check('speaker-behind' not in rules(turned_away), 'a speaker behind a player who turned away himself is no finding')
staged_behind = [dict(record(t, tag, 0.08, [behind]), staged=True) for t, tag in ((0.0, 'begin'), (2.0, 'opening'), (4.0, 'line'))]
check(next(f for f in sa.findings(staged_behind) if f['rule'] == 'speaker-behind')['severity'] == 1, "a staged scene's own mark behind is minor")
close = person('Garrus', (30.0, 0.0), 40, target='Chorban', role='bystander', squad=True)
check('too-close' in rules([record(0.0, 'begin', 0.08, [close]), record(2.0, 'opening', 0.08, [close])]), 'someone 0.3 m from the eyes is too close')
squad_back = person('Tali', (-120.0, 5.0), 100, target='Chorban', role='bystander', squad=True)
check('squad-behind' in rules([record(2.0, 'opening', 0.08, [squad_back])]), 'a squadmate right behind')

# relit (the owner, 2026-12-06): someone in sight, or the player's own body, in a director's custom light; the level's light is none.
lit = {'key': [2.0, 1.5, 0.0], 'fill': [1.0, 1.0, 1.0], 'rim': 5.0, 'from': 'camera', 'locked': True, 'rig': False, 'custom': True}
level = {'key': [1.0, 1.0, 1.0], 'fill': [1.0, 1.0, 1.0], 'rim': 0.0, 'from': 'key', 'locked': False, 'rig': False, 'custom': False}
wilson = lambda light, sight=True: dict(person('Wilson', (150.0, 0.0), 10), light=light, inSight=sight)
relit_scene = [record(0.0, 'begin', 0.08, [wilson(lit)]), record(2.0, 'opening', 0.08, [wilson(lit)])]
check('relit' in rules(relit_scene), 'a person in sight in custom light is relit')
check(next(f for f in sa.findings(relit_scene) if f['rule'] == 'relit')['severity'] == 2, 'relit is severity 2')
check('relit' not in rules([record(0.0, 'begin', 0.08, [wilson(level)]), record(2.0, 'opening', 0.08, [wilson(level)])]),
      "the level's light is no finding")
check('relit' not in rules([record(0.0, 'begin', 0.08, [wilson(lit, sight=False)]), record(2.0, 'opening', 0.08, [wilson(lit, sight=False)])]),
      'a relit person out of sight is no finding')
body = [record(0.0, 'begin', 0.08, [ahead(10)]), record(2.0, 'opening', 0.08, [ahead(10)])]
for b in body:
    b['people'][0]['light'] = lit
check('relit' in rules(body), "the player's own body in custom light is relit")
check('relit' not in rules(clean), 'records without a light are not judged')

# Someone in sight in one record and gone in the next without a dip: vanished-in-view (Udina after the hearing, 2026-11-19);
# hidden in the next likewise; after a dip, or out of sight before, nothing.
udina = lambda: dict(person('Udina', (200.0, 50.0), 10, target='Anderson', role='bystander'), inSight=True)
gone = [record(0.0, 'begin', 0.08, [ahead(10), udina()]), record(3.0, 'line-1', 0.08, [ahead(10)])]
check('vanished-in-view' in rules(gone), 'someone in sight gone in the next record is vanished-in-view')
hid = [record(0.0, 'begin', 0.08, [ahead(10), udina()]), record(3.0, 'line-1', 0.08, [ahead(10), dict(udina(), hidden=True)])]
check('vanished-in-view' in rules(hid), 'someone in sight hidden in the next record is vanished-in-view')
dipped = [record(0.0, 'begin', 0.08, [ahead(10), udina()]), record(3.0, 'after-dip', 0.08, [ahead(10)])]
named = [record(0.0, 'begin', 0.08, [ahead(10), dict(udina(), name='BioPawn_7', id='BioPawn_7')]),
         record(3.0, 'line-2', 0.08, [ahead(10), dict(udina(), name='Ambassador Udina', id='BioPawn_7')])]
check('vanished-in-view' not in rules(named), 'someone the subtitles named between two records (the same id) did not vanish')
check('vanished-in-view' not in rules(dipped), 'gone under a dip is no finding')
unseen = [record(0.0, 'begin', 0.08, [ahead(10), dict(udina(), inSight=False)]), record(3.0, 'line-1', 0.08, [ahead(10)])]
check('vanished-in-view' not in rules(unseen), 'gone while out of sight is no finding')
stays = [record(0.0, 'begin', 0.08, [ahead(10), udina()]), record(3.0, 'line-1', 0.08, [ahead(10), udina()])]
check('vanished-in-view' not in rules(stays), 'still there is no finding')
check('vanished-in-view' in sa.ABSOLUTE, 'a pop in view is never excused by a baseline')

# A scripted walk: left behind while someone walks beside Shepard and the walk is not paused; paused often.
walk_rec = lambda t, gap, paused, pauses: record(t, 'moment', gap, [], opening='moment', detached=True, conversation='moment_x',
                                                  walk={'paused': paused, 'gapM': gap, 'beside': 1, 'line': False, 'pauses': pauses, 'pausedS': 3.0})
check('walk-left-behind' in rules([walk_rec(1.0, 2.0, False, 0), walk_rec(3.0, 6.0, False, 0)]), 'a walk that left the player 6 m behind')
check('walk-left-behind' not in rules([walk_rec(1.0, 2.0, False, 0), walk_rec(3.0, 6.0, True, 1)]), 'a paused walk is not leaving him')
check('walk-pauses' in rules([walk_rec(1.0, 2.0, False, 1), walk_rec(9.0, 1.0, False, 5)]), 'five pauses in one walk')

# Grouping: two runs of the same conversation number on one day, minutes apart, are two scenes.
a = record(1.0, 'begin', 0.1, [ahead(10)])
b = dict(record(2.0, 'opening', 0.1, [ahead(10)]), _file='2026-11-12_20-09-00-000-1-test_dlg-opening.json')
check(len(sa.group([a, b])) == 2, 'records nine minutes apart are two runs')

# The baseline: a worse run is a regression, the same run is none, a scene not played is a note.
base = {'test_dlg': sa.numbers(clean)}
check(sa.compare(base, {'test_dlg': sa.numbers(clean)}) == [], 'the same run is no regression')
worse = sa.compare(base, {'test_dlg': sa.numbers(look)})
check(any('looks at his body' in w for _, w in worse) or any('new finding' in w for _, w in worse), f'a worse run regresses: {worse}')
check(sa.compare(base, {}) == [('test_dlg', 'not played in this run')], 'a scene not played is a note')
# A body away from the eyes is never excused by a baseline that already had it (the council hearing, 2026-11-13).
cut_base = {'test_dlg': sa.numbers(cut)}
again = sa.compare(cut_base, {'test_dlg': sa.numbers(cut)})
check(any('never excused' in w for _, w in again), f'eyes-off-body in the baseline still fails: {again}')
check(any('whatever the baseline' in w for _, w in again), f'a 90th-percentile gap of 0.3 m or more still fails: {again}')

# The drawn hands against the controllers (research/69 "Seeing the body in the audit", 2026-11-13): two settled records with a
# wrist 0.3 m or more off are a finding, never excused by a baseline; one is not; records without the measure are not judged.
def with_hands(st, left, right):
    st['player']['hands'] = {'firstPerson': True, 'left': {'fromGripM': left, 'inView': True},
                             'right': {'fromGripM': right, 'inView': True}}
    return st


left_behind = [with_hands(record(t, 'moment', 0.0, [], opening='moment'), 0.07, 3.85) for t in (0.0, 1.5, 3.0, 4.5)]
check('hands-off-controllers' in rules(left_behind), 'a body left behind (its hands 3.85 m off) is hands-off-controllers')
check('hands-off-controllers' not in rules(left_behind[:2]), 'one settled record off is not enough (the first is before the scene settled)')
held = [with_hands(record(t, 'moment', 0.0, [], opening='moment'), 0.07, 0.08) for t in (0.0, 1.5, 3.0, 4.5)]
check('hands-off-controllers' not in rules(held), 'hands on the controllers are no finding')
check('hands-off-controllers' not in rules([record(t, 'moment', 0.0, [], opening='moment') for t in (0.0, 1.5, 3.0, 4.5)]),
      'records without the measure are not judged')
# A hand hand contact held off its goal stands at a wall by design (`heldOffM`, 2026-12-06: veetor_door's right hand held 0.35 m at
# the door's wall, 0.36 m from its controller): only the rest of its gap counts.
at_wall = [with_hands(record(t, 'line', 0.0, []), 0.06, 0.36) for t in (0.0, 2.0, 4.0, 6.0)]
for st in at_wall:
    st['player']['hands']['right']['heldOffM'] = 0.35
check('hands-off-controllers' not in rules(at_wall), 'a hand held off at a wall by hand contact is no hands-off-controllers')
for st in at_wall:
    st['player']['hands']['right']['heldOffM'] = 0.05
check('hands-off-controllers' in rules(at_wall), 'a hand held 0.05 m but 0.36 m off is still hands-off-controllers')
lb_base = {'test_dlg': sa.numbers(left_behind)}
check(any('hands-off-controllers again' in w for _, w in sa.compare(lb_base, {'test_dlg': sa.numbers(left_behind)})),
      'hands-off-controllers in the baseline still fails')

# Drawn, not only placed (research/69 "Obvious bugs, measured", 2026-11-13): the body in view but undrawn for a second, someone
# in sight undrawn, a near plane over 15 units; the body's and the plane's never excused by a baseline.
def drawn(st, body_ago, near=10.0, in_view=True):
    with_hands(st, 0.07, 0.07)
    st['player']['hands']['left']['inView'] = in_view
    st['player']['hands']['right']['inView'] = in_view
    st['player']['bodyDrawnAgoS'] = body_ago
    st['player']['nearPlane'] = near
    return st


vanished = [drawn(record(t, 'line', 0.05, [ahead(10)]), 4.0) for t in (0.0, 2.0, 4.0)]
check('body-not-drawn' in rules(vanished), 'a body in view not drawn for 4 s is body-not-drawn')
check('body-not-drawn' not in rules([drawn(record(t, 'line', 0.05, [ahead(10)]), 0.01) for t in (0.0, 2.0, 4.0)]),
      'a body drawn this frame is no finding')
check('body-not-drawn' not in rules([drawn(record(t, 'line', 0.05, [ahead(10)]), 4.0, in_view=False) for t in (0.0, 2.0, 4.0)]),
      'a body out of view (no wrist inside the view) is not judged')
check('body-not-drawn' not in rules([record(t, 'line', 0.05, [ahead(10)]) for t in (0.0, 2.0, 4.0)]), 'records without the measure are not judged')
check(any('body-not-drawn again' in w for _, w in sa.compare({'test_dlg': sa.numbers(vanished)}, {'test_dlg': sa.numbers(vanished)})),
      'body-not-drawn in the baseline still fails')


def seen(p, ago, in_sight=True):
    p['inSight'] = in_sight
    p['drawnAgoS'] = ago
    return p


check('person-not-drawn' in rules([drawn(record(t, 'line', 0.05, [seen(ahead(10), 3.0)]), 0.01) for t in (0.0, 2.0, 4.0)]),
      'someone in sight not drawn for 3 s is person-not-drawn')
check('person-not-drawn' not in rules([drawn(record(t, 'line', 0.05, [seen(ahead(10), 3.0, in_sight=False)]), 0.01) for t in (0.0, 2.0, 4.0)]),
      'someone out of sight is not judged')
# A record the mod wrote on a cut (its `cut` counter changed): the teleport's tick, before a frame drew the new view. Who came into
# sight by the cut is not judged there (Thane at his table, behind the player for 38 s, in the record of the dip that sat Shepard
# facing him: noras_starter_h, lane FIX2); still undrawn in the next record, the finding stands.
def cutn(st, n):
    st['cut'] = n
    return st


thane = [cutn(drawn(record(t, 'tick', 0.1, [seen(ahead(10), t, in_sight=False)]), 0.01), 21) for t in (0.0, 2.0, 4.0)]
at_cut = thane + [cutn(drawn(record(6.0, 'moved', 0.1, [seen(ahead(10), 6.0)]), 0.01), 22),
                  cutn(drawn(record(6.5, 'after-dip', 0.1, [seen(ahead(10), 0.03)]), 0.01), 22)]
check('person-not-drawn' not in rules(at_cut), 'someone in sight in the record written on a cut (before a frame drew) is not judged')
still_undrawn = at_cut[:4] + [cutn(drawn(record(7.0, 'tick', 0.1, [seen(ahead(10), 7.0)]), 0.01), 22)]
check('person-not-drawn' in rules(still_undrawn), 'still undrawn in the record after the cut is person-not-drawn')
# A moment's records list the people it hides (2026-12-05): one hidden in a record, shown in sight and undrawn in the next, is named
# as shown by the scene (Jacob at Tali's return, research/119 section 5.2); the finding is the same.
def hid(p):
    p['hidden'] = True
    return p


jacob = [drawn(record(t, 'moment', 0.1, [hid(seen(ahead(10), t, in_sight=False))]), 0.01) for t in (0.0, 2.0, 4.0)] + \
        [drawn(record(6.0, 'moment-end', 0.1, [seen(ahead(10), 6.0)]), 0.01)]
shown = [f['detail'] for f in sa.findings(jacob) if f['rule'] == 'person-not-drawn']
check(len(shown) == 1 and 'shown in sight' in shown[0], f'a person a moment hid, shown undrawn in sight, is named so: {shown}')
check(all('shown in sight' not in f['detail'] for f in sa.findings(still_undrawn)), 'one never hidden is not named as shown')
check('near-plane' in rules([drawn(record(t, 'line', 0.05, [ahead(10)]), 0.01, near=180.0) for t in (0.0, 2.0, 4.0)]),
      "the director's near plane (180 units) is near-plane")
check('near-plane' not in rules([drawn(record(t, 'line', 0.05, [ahead(10)]), 0.01, near=10.0) for t in (0.0, 2.0, 4.0)]),
      "the on-foot near plane is no finding")

# The sequels write ME1's records (game/SequelConversationWorld, lane FPC4: `game` LE2 or LE3, no wall scan, no circle): the same
# rules judge them (Samara on ME2's Normandy, in sight 2.9 m away and never drawn, 2026-11-20), and a scene of each game is its own.
def sequel(st, game):
    st['game'] = game
    st['_file'] = st['_file'].replace('test_dlg', f'{game}_dlg')
    return st


samara = [sequel(drawn(record(t, 'tick', 0.12, [seen(ahead(10), 9.0)]), 0.01), 'LE2') for t in (0.0, 2.0, 4.0)]
check('person-not-drawn' in rules(samara), "a sequel's record: someone in sight never drawn is person-not-drawn")
body_gone = [sequel(drawn(record(t, 'tick', 0.12, [ahead(10)]), 5.0), 'LE3') for t in (0.0, 2.0, 4.0)]
check('body-not-drawn' in rules(body_gone), "a sequel's record: the body in view undrawn is body-not-drawn")
mixed = [sequel(record(0.0, 'opening', 0.05, [ahead(10)]), 'LE2'), sequel(record(0.5, 'opening', 0.05, [ahead(10)]), 'LE3')]
check(len(sa.group(mixed)) == 2, 'an ME2 and an ME3 scene with the same number are two scenes')
check(sa.scene_key([mixed[0]]) == 'LE2:test_dlg' and sa.scene_key(clean) == 'test_dlg', "a sequel's scene key names its game; ME1's not")

# The conversational circle on the sequels (game/SequelCircle.inc, lane FPC5): the owner stays put; someone else walks into the
# circle. The owner walked 2 m by a walk of ours is owner-walked (the broken run `mevr convo circle ownerwalks on`); an authored
# walk (no kind) or anyone else's walk into the circle is no finding.
def owner(at, walk=None):
    return dict(person('Tali', at, 10), owner=True, walk=walk)


into = {'phase': 'walking', 'to': [150.0, 200.0, 0.0], 'kind': 'circle'}
owner_walks = [sequel(record(0.0, 'opening', 0.05, [owner((150.0, 0.0))]), 'LE2'),
               sequel(record(2.0, 'tick', 0.05, [owner((150.0, 120.0), into)]), 'LE2'),
               sequel(record(4.0, 'tick', 0.05, [owner((150.0, 200.0), dict(into, phase='arrived'))]), 'LE2')]
check('owner-walked' in rules(owner_walks), "the owner walked 2 m into the circle is owner-walked")
walked_before = [sequel(record(2.0, 'opening', 0.05, [owner((150.0, 200.0), dict(into, phase='arrived', **{'from': [150.0, 0.0, 0.0]}))]),
                        'LE2')]
check('owner-walked' in rules(walked_before), "the owner's walk over before the first record is owner-walked by its walk.from")
authored = [sequel(record(0.0, 'opening', 0.05, [owner((150.0, 0.0))]), 'LE2'),
            sequel(record(4.0, 'tick', 0.05, [owner((150.0, 200.0))]), 'LE2')]
check('owner-walked' not in rules(authored), "the owner's own authored walk (no kind) is no finding")
joiner = lambda at, walk=None: dict(person('Prazza', at, 10, role='listener'), walk=walk)
others_walk = [sequel(record(0.0, 'opening', 0.05, [owner((150.0, 0.0)), joiner((400.0, 300.0))]), 'LE2'),
               sequel(record(4.0, 'tick', 0.05, [owner((150.0, 0.0)), joiner((120.0, 120.0), dict(into, phase='arrived'))]), 'LE2')]
check(rules(others_walk) == set(), f"someone else's walk into the circle is no finding: {rules(others_walk)}")

# The scene's hands on a head-driven body (research/le2-conversations-in-world.md section 14): the drink's sip with the glass at
# the drawn mouth is no finding; the same sip with the glass where the animated face was (lane FPC7's carry, 1 m off) is.
def scene_hands(st, face_weight, glass_m, applied=True, to_mouth=0.05):
    side = {'source': 'face' if face_weight >= 0.99 else 'place', 'faceWeight': face_weight, 'fromMouthM': 0.1,
            'toDrivenMouthM': to_mouth, 'clamped': False}
    props = [{'component': 'GlassShort02', 'bone': 'Wrist_Right', 'lagM': 0.0, 'fromMouthM': glass_m}] if glass_m is not None else []
    st['player'].update(armsScene=True, sceneHands={'applied': applied, 'left': None, 'right': side, 'writes': 10, 'props': props})
    return st


sip = [scene_hands(record(t, 'moment', 0.05, [], opening='moment'), 1.0, 0.08) for t in (0.0, 1.5)]
check('prop-off-mouth' not in rules(sip), 'the glass at the drawn mouth for the sip is no finding')
carried = [scene_hands(record(t, 'moment', 0.05, [], opening='moment'), 1.0, 1.02, applied=False) for t in (0.0, 1.5)]
check('prop-off-mouth' in rules(carried), "the glass at the animated face, 1 m from the drawn mouth, is prop-off-mouth")
at_bar = [scene_hands(record(t, 'moment', 0.05, [], opening='moment'), 0.0, 0.6) for t in (0.0, 1.5)]
check('prop-off-mouth' not in rules(at_bar), 'the glass on the bar (the hand away from the face) is no finding')
armour = [scene_hands(record(t, 'moment', 0.05, [], opening='moment'), 1.0, 0.08) for t in (0.0, 1.5)]
for st in armour:
    st['player']['sceneHands']['props'][0]['hand'] = 'right'
    st['player']['sceneHands']['props'].append({'component': 'Chest', 'bone': 'Chest2', 'hand': None, 'lagM': 0.0, 'fromMouthM': 0.34})
check('prop-off-mouth' not in rules(armour), "armour on the chest (no hand) is not what the hand brings to the mouth")
no_props = [scene_hands(record(t, 'moment', 0.05, [], opening='moment'), 1.0, None, to_mouth=0.4) for t in (0.0, 1.5)]
check('prop-off-mouth' in rules(no_props), "without props the applied goal's own distance from the drawn mouth judges")

# The authored-motion rule (research/76 section 3.4): the controllers still in the head's axes, the drawn chest moving against the
# drawn head is Shepard's animation on the player's body; the base pose holds it still; moving hands are not a still stretch.
def with_chest(st, chest, grips=((-0.2, -0.3, -0.3), (0.2, -0.3, -0.3))):
    st['player']['hands'] = {'firstPerson': True, 'left': None, 'right': None, 'chestInHead': list(chest),
                             'gripsInHead': [list(g) for g in grips]}
    return st


bobbing = [with_chest(record(2.0 + t, 'line', 0.05, [ahead(10)]), (-25.0, 0.0, -3.0 * (t % 2))) for t in range(5)]
check('authored-motion' in rules(bobbing), 'a chest bobbing 3 units against a still head with still controllers is authored-motion')
based = [with_chest(record(2.0 + t, 'line', 0.05, [ahead(10)]), (-25.0, 0.0, 0.1 * (t % 2))) for t in range(5)]
check('authored-motion' not in rules(based), 'the base pose: the chest within 0.5 units is no finding')
reaching = [with_chest(record(2.0 + t, 'line', 0.05, [ahead(10)]), (-25.0, 0.0, -3.0 * (t % 2)),
                       grips=((-0.2, -0.3, -0.3 - 0.1 * t), (0.2, -0.3, -0.3))) for t in range(5)]
check('authored-motion' not in rules(reaching), 'a reaching hand is no still stretch')

# The formation (research/69 item 46, the owner's rule of 2026-11-22: everyone where everyone sees everyone): Kaidan between the
# player and Anderson, two settled records running, is in-a-line; the same three in a triangle are not; a staged scene's line is
# reported at severity 1; someone 9 m away is not of the group.
lined = [record(t, 'line', 0.05, [person('Anderson', (300.0, 0.0), 10), person('Kaidan', (150.0, 10.0), 10, role='listener')])
         for t in (4.0, 6.0, 8.0)]
check('in-a-line' in rules(lined), 'three in a line are in-a-line')
triangle = [record(t, 'line', 0.05, [person('Anderson', (300.0, 0.0), 10), person('Kaidan', (150.0, 150.0), 10, role='listener')])
            for t in (4.0, 6.0, 8.0)]
check('in-a-line' not in rules(triangle), f'a triangle is no line: {rules(triangle)}')
staged_line = [dict(st, staged=True) for st in lined]
check([f['severity'] for f in sa.findings(staged_line) if f['rule'] == 'in-a-line'] == [1], "a staged scene's line is severity 1")
far_line = [record(t, 'line', 0.05, [person('Anderson', (300.0, 0.0), 10), person('Nihlus', (900.0, 0.0), 10, role='listener')])
            for t in (4.0, 6.0, 8.0)]
check('in-a-line' not in rules(far_line), 'someone 9 m away is not of the group')
# The player who walked off his place by stick (the block of 2026-12-06): a line through him is his vantage, not the formation's;
# the people among themselves are still judged; a walk too short, or the eyes still at the place, keeps the line.
def stood(st, place, walked_m):
    import copy
    st = copy.deepcopy(st)
    st['player']['walk'] = {'circle': list(place), 'walkedM': walked_m}
    return st
check('in-a-line' not in rules([stood(st, (-200.0, 0.0, 0.0), 2.0) for st in lined]),
      'a line through the player who walked 2 m off his place is his own')
check('in-a-line' in rules([stood(st, (-200.0, 0.0, 0.0), 0.3) for st in lined]), 'a 0.3 m walk keeps the line')
check('in-a-line' in rules([stood(st, (10.0, 0.0, 0.0), 2.0) for st in lined]), 'the eyes back at the place keep the line')
three_lined = [record(t, 'line', 0.05, [person('Anderson', (300.0, 300.0), 10), person('Kaidan', (300.0, 0.0), 10, role='listener'),
                                         person('Udina', (300.0, -300.0), 10, role='listener')]) for t in (4.0, 6.0, 8.0)]
check('in-a-line' in rules([stood(st, (-200.0, 0.0, 0.0), 2.0) for st in three_lined]),
      'three people in a line among themselves are still judged when the player walked off')
# A silent bystander 4 m behind the player, the player between it and the speaker (Illium's contact, Aria's first meeting, the
# block of 2026-12-06): not of the group, as the mod's circle has it (silentNearUnits); the same bystander 2 m behind is, and so is
# one who speaks once in the play, or a squadmate.
def behind(t, x, role='bystander', squad=False):
    owner_p = dict(person('Contact', (300.0, 0.0), 10), owner=True)
    return record(t, 'line', 0.05, [owner_p, person('Extra', (x, 10.0), 10, role=role, squad=squad)])
check('in-a-line' not in rules([behind(t, -400.0) for t in (4.0, 6.0, 8.0)]), 'a silent bystander 4 m behind is not of the group')
check('in-a-line' in rules([behind(t, -200.0) for t in (4.0, 6.0, 8.0)]), 'a silent bystander 2 m behind is of the group')
check('in-a-line' in rules([behind(4.0, -400.0, role='speaker')] + [behind(t, -400.0) for t in (6.0, 8.0, 10.0)]),
      'one who speaks in the play is of the group')
check('in-a-line' in rules([behind(t, -400.0, squad=True) for t in (4.0, 6.0, 8.0)]), 'a squadmate is of the group')

# The clusters (research/69 item 48, the owner, 2026-11-22: "the focus is speaker visibility"): Kaidan right between the player and
# Anderson while Anderson speaks, two settled records running, is speaker-hidden; one record alone is not; Kaidan beside the line of
# sight is not; Kaidan between Anderson and Ashley, whom he speaks to, is; an authored formation the mod kept is severity 1.
def hiding(t, kaidan, listener=None):
    people = [person('Anderson', (300.0, 0.0), 10), person('Kaidan', kaidan, 10, role='bystander')]
    if listener:
        people.append(person('Ashley', listener, 10, role='listener'))
    return record(t, 'line', 0.05, people)


hidden = [hiding(t, (150.0, 10.0)) for t in (4.0, 6.0, 8.0)]
check('speaker-hidden' in rules(hidden), 'someone right between the player and the speaker is speaker-hidden')
check('speaker-hidden' not in rules([hiding(4.0, (150.0, 10.0)), hiding(6.0, (150.0, 150.0)), hiding(8.0, (150.0, 10.0))]),
      'one record alone is no finding')
check('speaker-hidden' not in rules([hiding(t, (150.0, 80.0)) for t in (4.0, 6.0, 8.0)]), 'beside the line of sight is no finding')
to_ashley = [hiding(t, (300.0, -150.0), listener=(300.0, -300.0)) for t in (4.0, 6.0, 8.0)]
check('speaker-hidden' in rules(to_ashley), 'someone between the speaker and the one spoken to is speaker-hidden')
kept = [dict(st, authored={'kind': 'a rank', 'kept': True}) for st in hidden]
check([f['severity'] for f in sa.findings(kept) if f['rule'] == 'speaker-hidden'] == [1], "an authored formation kept: severity 1")

# The authored formation's rule over a record (core/vr/ConversationWorld's AuthoredFormation): Kirrahe's men facing him are an
# audience; an ordinary group is none; the squad never counts.
def facing(at, toward):
    import math as _m
    return _m.degrees(_m.atan2(toward[1] - at[1], toward[0] - at[0]))


speech = record(4.0, 'line', 0.05, [dict(person('Kirrahe', (300.0, 0.0), 10), owner=True)])
speech['others'] = [{'name': f'Salarian{i}', 'at': [500.0, -200.0 + 100.0 * i, 0.0],
                     'yaw': facing((500.0, -200.0 + 100.0 * i), (300.0, 0.0))} for i in range(5)]
found = sa.authored_formation(speech)
check(found is not None and found[0] == 'an audience' and found[1] == 'Kirrahe' and len(found[2]) == 5, f'the speech: {found}')
plain = record(4.0, 'line', 0.05, [dict(person('Anderson', (300.0, 0.0), 10), owner=True),
                                   dict(person('Kaidan', (-50.0, 170.0), 10, role='bystander', squad=True), yaw=facing((-50.0, 170.0), (300.0, 0.0))),
                                   dict(person('Ashley', (-50.0, -170.0), 10, role='bystander', squad=True), yaw=facing((-50.0, -170.0), (300.0, 0.0)))])
check(sa.authored_formation(plain) is None, f'an ordinary group with the squad facing the owner: {sa.authored_formation(plain)}')

# The walk guard failing (lane RULES1, docs/scene-confidence-plan.md step 2): the records' `player.walk.audit` (the sequels' walk audit,
# each walked stretch traced apart from the guard). A count above 0 in any record is the rule's finding, never excused by a baseline;
# a guarded walk with nothing found, a scene that never walked and ME1's records without the audit are no finding.
def walked(st, guard=True, **counts):
    audit = {'stretches': 12, 'auditedM': 3.0, 'throughWall': 0, 'wallBy': '', 'wallAtS': -1.0, 'offLedge': 0, 'ledgeM': 0.0,
             'ledgeAtS': -1.0, 'acrossTrigger': 0, 'triggerBy': '', 'triggerAtS': -1.0}
    audit.update(counts)
    st['player']['walk'] = {'guard': guard, 'walkedM': 3.0, 'audit': audit}
    return sequel(st, 'LE2')


def walk_rules(records):
    return {r for r in rules(records) if r.startswith('walk-')}


guarded = [walked(record(t, 'tick', 0.05, [ahead(10)])) for t in (0.0, 2.0, 4.0)]
check(walk_rules(guarded) == set(), f'a guarded walk with nothing found is no finding: {walk_rules(guarded)}')
through = [walked(record(0.0, 'opening', 0.05, [ahead(10)])),
           walked(record(2.0, 'tick', 0.05, [ahead(10)]), guard=False, throughWall=1, wallBy='StaticMeshCollectionActor_1369', wallAtS=1.6),
           walked(record(4.0, 'tick', 0.05, [ahead(10)]), guard=False, throughWall=3, wallBy='StaticMeshCollectionActor_1369', wallAtS=1.6)]
check(walk_rules(through) == {'walk-through-wall'}, f'a walk through the doorway frame is walk-through-wall alone: {walk_rules(through)}')
detail = next(f for f in sa.findings(through) if f['rule'] == 'walk-through-wall')
check('3 of 12' in detail['detail'] and 'StaticMeshCollectionActor_1369' in detail['detail'] and detail['at'] == 2.0 and detail['severity'] == 3,
      f"the finding names the count, the blocker and the first record: {detail}")
ledge = [walked(record(t, 'tick', 0.05, [ahead(10)]), offLedge=1, ledgeM=2.1, ledgeAtS=3.0) for t in (2.0, 4.0)]
check(walk_rules(ledge) == {'walk-off-ledge'} and '2.10 m' in next(f['detail'] for f in sa.findings(ledge) if f['rule'] == 'walk-off-ledge'),
      f'a walk off the platform is walk-off-ledge: {sa.findings(ledge)}')
# The ledge's edge (lane WALK2): the walk stopped with the drawn eyes over a drop (ME1's Wrex at Fist's: 1.9 m); older records without
# the count are no finding.
eyes_drop = [walked(record(t, 'tick', 0.05, [ahead(10)]), eyesOverDrop=1, eyesDropM=1.9, eyesDropAtS=1.6) for t in (2.0, 4.0)]
check(walk_rules(eyes_drop) == {'walk-eyes-over-drop'} and '1.90 m' in next(f['detail'] for f in sa.findings(eyes_drop) if f['rule'] == 'walk-eyes-over-drop'),
      f'a walk that leaves the eyes over the drop is walk-eyes-over-drop: {sa.findings(eyes_drop)}')
check(walk_rules(guarded) == set(), 'records without eyesOverDrop (before lane WALK2) are no finding')
trigger = [walked(record(t, 'tick', 0.05, [ahead(10)]), acrossTrigger=1, triggerBy='BioTriggerStream_10', triggerAtS=0.4) for t in (0.5, 2.0)]
check(walk_rules(trigger) == {'walk-across-trigger'}, f'a step across the script trigger is walk-across-trigger: {walk_rules(trigger)}')
early = [walked(record(0.0, 'begin', 0.05, [ahead(10)]), acrossTrigger=1, triggerBy='BioTriggerVolume_11', triggerAtS=0.2)]
check('walk-across-trigger' in walk_rules(early), 'the walk rules count before the scene settled too (a step is a step)')
moment_walk = [walked(record(t, 'moment', 0.0, [], opening='moment'), throughWall=1, wallBy='SFXDoor_5') for t in (0.0, 1.5)]
check(walk_rules(moment_walk) == {'walk-through-wall'}, "a moment's view walked through a door is walk-through-wall")
check(walk_rules([record(t, 'line', 0.05, [ahead(10)]) for t in (0.0, 2.0, 4.0)]) == set(), "ME1's records (no walk audit) are not judged")
odd = [sequel(record(t, 'tick', 0.05, [ahead(10)]), 'LE3') for t in (0.0, 2.0)]
for st in odd:
    st['player']['walk'] = {'guard': True, 'audit': None}
check(walk_rules(odd) == set(), 'a record whose audit is null is not judged')
for rule in ('walk-through-wall', 'walk-off-ledge', 'walk-across-trigger', 'walk-eyes-over-drop'):
    check(rule in sa.ABSOLUTE and rule in sa.RULES and sa.RULES[rule][0] == 3, f'{rule}: severity 3, never excused by a baseline')
again = sa.compare({'LE2:test_dlg': sa.numbers(through)}, {'LE2:test_dlg': sa.numbers(through)})
check(any('walk-through-wall again' in w for _, w in again), f'walk-through-wall in the baseline still fails: {again}')
clean_base = sa.compare({'LE2:test_dlg': sa.numbers(guarded)}, {'LE2:test_dlg': sa.numbers(guarded)})
check(clean_base == [], f'the guarded walk against itself is no regression: {clean_base}')

# The pose-jump property (lane POSE1): the sequels' records carry `motion` (the scene's live counts so far); the first record that
# counts a jump is the finding, with the last record's totals; none without `motion` (ME1's) or with 0.
def with_motion(records, counts):
    for st, n in zip(records, counts):
        if n is None:
            continue
        st['motion'] = {'poseJumps': n, 'poseJumpYaw': n, 'poseJumpPlace': 0, 'poseJumpPose': 0, 'poseJumpMaxDeg': 74.0 if n else 0.0,
                        'poseJumpMaxCm': 0.0, 'poseJumpWho': 'Jacob' if n else '', 'poseJumpWhat': 'yaw 74 deg' if n else '',
                        'poseJumpAtS': 3.4 if n else -1.0, 'facing': False, 'poseBlend': False}
    return records


snappy = with_motion([record(0.0, 'begin', 0.08, [ahead(10)]), record(2.0, 'opening', 0.08, [ahead(8)]),
                      record(5.0, 'line-3', 0.07, [ahead(12)])], [0, 2, 5])
pose = [f for f in sa.findings(snappy) if f['rule'] == 'pose-jump']
check(len(pose) == 1 and pose[0]['who'] == 'Jacob' and '5 jumps drawn' in pose[0]['detail'] and pose[0]['tag'] == 'opening',
      f'jumps in the records are one pose-jump finding with the totals: {pose}')
smooth = with_motion([record(0.0, 'begin', 0.08, [ahead(10)]), record(2.0, 'opening', 0.08, [ahead(8)])], [0, 0])
check('pose-jump' not in rules(smooth), 'a scene whose counts stay 0 has no pose-jump')
check('pose-jump' not in rules(clean), "records without `motion` (ME1's) are not judged for pose jumps")
check(sa.RULES['pose-jump'][0] == 2 and 'pose-jump' not in sa.ABSOLUTE, 'pose-jump: severity 2, a baseline may hold it')

# The walk-in rules (research/110 section 11): `motion` carries the walk-ins' tally; legs on the spot past 0.5 s is walk-on-spot,
# a carried walk-in arriving over 50 cm from its mark is walk-in-off-mark; the first record that reaches a limit is the finding.
def with_walk_ins(records, on_spot, arrival, mode='walk'):
    for st, s, cm in zip(records, on_spot, arrival):
        st['motion'] = {'walkInMode': mode, 'walkIns': 2, 'walkInsCarried': 1, 'walkInsArrived': 1, 'walkInsCutShort': 0,
                        'walkInMaxArrivalCm': cm, 'walkInOnSpotS': s, 'walkInOnSpotFootCm': 3.0 if s else 0.0}
    return records


held = with_walk_ins([record(0.0, 'begin', 0.08, [ahead(10)]), record(2.0, 'opening', 0.08, [ahead(8)]),
                      record(5.0, 'line-3', 0.07, [ahead(12)])], [0.0, 1.2, 3.85], [0.0, 0.0, 12.0], mode='lock')
spot = [f for f in sa.findings(held) if f['rule'] == 'walk-on-spot']
check(len(spot) == 1 and spot[0]['tag'] == 'opening' and '3.85 s' in spot[0]['detail'] and 'lock' in spot[0]['detail'],
      f'legs on the spot in the records are one walk-on-spot finding with the totals: {spot}')
check('walk-in-off-mark' not in rules(held), 'an arrival 12 cm from its mark is no finding')
aimed_off = with_walk_ins([record(0.0, 'begin', 0.08, [ahead(10)]), record(4.0, 'line-2', 0.08, [ahead(8)])], [0.0, 0.0], [0.0, 204.0])
off = [f for f in sa.findings(aimed_off) if f['rule'] == 'walk-in-off-mark']
check(len(off) == 1 and '204 cm' in off[0]['detail'] and '1 carried' in off[0]['detail'],
      f'an arrival 2 m off its mark is walk-in-off-mark: {off}')
check('walk-on-spot' not in rules(aimed_off), 'walks that moved are no walk-on-spot')
walked = with_walk_ins([record(0.0, 'begin', 0.08, [ahead(10)]), record(2.0, 'opening', 0.08, [ahead(8)])], [0.0, 0.3], [0.0, 30.0])
check(not {'walk-on-spot', 'walk-in-off-mark'} & rules(walked), 'under both limits (0.3 s, 30 cm) is no finding')
check(not {'walk-on-spot', 'walk-in-off-mark'} & rules(clean), 'records without the walk-in tally are not judged for walk-ins')
check(sa.RULES['walk-on-spot'][0] == 3 and sa.RULES['walk-in-off-mark'][0] == 2, 'walk-on-spot severity 3, walk-in-off-mark 2')

# Set entries (lane RUNS2): two entries of one conversation keep their own baseline keys by the runner's windows, a moment and
# another conversation keep theirs, a broken run's window is marked, and a set entry the baseline lacks regresses on its findings.
import datetime
import json
import tempfile
folder = tempfile.mkdtemp(prefix='mevr-scene-audit-')
entries_file = os.path.join(folder, 'audit-entries.jsonl')
with open(entries_file, 'w', encoding='utf-8') as f:
    for row in ({'game': 'LE2', 'key': 'LE2:tali_intro', 'id': 'reintroduction', 'canary': None,
                 'since': '2026-11-12T20:00:00', 'until': '2026-11-12T20:00:20'},
                {'game': 'LE2', 'key': 'LE2:tali_intro', 'id': 'walk-up', 'canary': None,
                 'since': '2026-11-12T20:00:30', 'until': '2026-11-12T20:00:50'},
                {'game': 'LE2', 'key': 'LE2:other', 'id': None, 'canary': 'in-your-face',
                 'since': '2026-11-12T20:00:51', 'until': '2026-11-12T20:00:59'}):
        f.write(json.dumps(row) + '\n')
    f.write('not json\n')
windows = sa.load_entries(entries_file)
check(len(windows) == 3 and isinstance(windows[0]['since'], datetime.datetime), f'the windows read (a bad line skipped): {windows}')
check(sa.load_entries(os.path.join(folder, 'none.jsonl')) == [], 'no windows file: no windows')
first = [sequel(record(t, 'tick', 0.05, [ahead(10)], conversation='BioConversation tali_intro_d.tali_intro_dlg'), 'LE2') for t in (5.0, 7.0)]
second = [sequel(record(t, 'tick', 0.05, [ahead(10)], conversation='BioConversation tali_intro_d.tali_intro_dlg'), 'LE2') for t in (35.0, 37.0)]
moment = [sequel(record(t, 'moment', 0.0, [], opening='moment', conversation='SeqAct_Interp BioD_X.Tali.SeqAct_Interp_0'), 'LE2') for t in (2.0, 3.5)]
check(sa.baseline_key(first, windows) == 'LE2:tali_intro_dlg#reintroduction' and sa.baseline_key(second, windows) == 'LE2:tali_intro_dlg#walk-up',
      f'each entry its own key: {sa.baseline_key(first, windows)}, {sa.baseline_key(second, windows)}')
check(sa.baseline_key(first, []) == 'LE2:tali_intro_dlg', 'without windows the key is the scene key (as before)')
check(sa.baseline_key(moment, windows) == moment[-1]['game'] + ':' + moment[-1]['conversation'], "the entry's moment keeps its matinee's key")
late = [sequel(record(t, 'tick', 0.05, [ahead(10)], conversation='x_dlg'), 'LE2') for t in (55.0, 56.0)]
check((sa.entry_of(late, windows) or {}).get('canary') == 'in-your-face', "a broken run's scene is in its canary's window")
ME3 = [sequel(record(t, 'tick', 0.05, [ahead(10)], conversation='BioConversation tali_intro_d.tali_intro_dlg'), 'LE3') for t in (5.0, 7.0)]
check(sa.entry_of(ME3, windows) is None, "another game's window doesn't take a scene")
bad = dict(sa.numbers(guarded), findings=['speaker-hidden', 'face-off-you'])
unbased = sa.compare({}, {'LE2:a#reintroduction': bad}, played={'LE2:a#reintroduction'})
check(len(unbased) == 1 and not sa.is_note(unbased[0][1]) and 'speaker-hidden' in unbased[0][1],
      f'a set entry the baseline lacks regresses on its findings: {unbased}')
outside = sa.compare({}, {'LE2:a': bad})
check(len(outside) == 1 and sa.is_note(outside[0][1]) and 'face-off-you' in outside[0][1], f'outside the set, a note naming them: {outside}')
check(all(sa.is_note(w) for _, w in sa.compare({}, {'LE2:a#x': sa.numbers(guarded)}, played={'LE2:a#x'})), 'a clean unbaselined entry: a note')
check(sa.is_note('not played in this run'), "a scene the run didn't play stays a note")

print(f"scene audit tests: {'ok' if not failures else f'{len(failures)} FAILED'}")
sys.exit(1 if failures else 0)
