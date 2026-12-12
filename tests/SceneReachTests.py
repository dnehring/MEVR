# SPDX-License-Identifier: MIT
"""Tests for tools/scene-reach.py (research/99, lane REACH1): the nav graph's walk up to a use spot (a door marker preferred, the
floor's one-way specs honoured, waypoints thinned), the start a player reaches (a use, a touch, else the script fired from the
event's first action), the arrival that brings the start's package (visible in a save before a ride, a ride a run saw, the map's own
`open` before a save that only stands on the map) and a romance scene refused. Synthetic records only (made-up names, no game data).
Run: python -I tests/SceneReachTests.py (ctest mevr-scene-reach)."""
import importlib.util
import os
import sys
import tempfile
from unittest.mock import patch

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_reach', os.path.join(HERE, '..', 'tools', 'scene-reach.py'))
reach = importlib.util.module_from_spec(spec)
spec.loader.exec_module(reach)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


with tempfile.TemporaryDirectory() as root:
    os.mkdir(os.path.join(root, 'Test'))
    wheel = os.path.join('Test', 'Save_0001.pcsav')
    foot = os.path.join('Test', 'Save_0002.pcsav')
    for rel in (wheel, foot):
        open(os.path.join(root, rel), 'wb').close()
    rides = [dict(id=f'ride{i}', save=wheel, route=[f'pick {i}'], loadArgs=['-ArriveAtWheel']) for i in (0, 1)]
    info = dict(map='test', location=[0, 0, 0], visible=['room'], loaded=['room'])
    with patch.object(reach, 'save_root', return_value=root), patch.object(reach, 'read_save', return_value=info):
        found = reach.arrivals('LE3', root, {'LE3': rides})
    check([r['id'] for r in found] == ['ride0', 'ride1', 'save:Test/Save_0002.pcsav'],
          'a wheel arrival needs its route, ordinary saves remain direct')


def node(name, at, cls='PathNode', package='BioD_Test_100'):
    return {'kind': 'node', 'package': package, 'path': f'TheWorld.PersistentLevel.{name}', 'class': cls, 'at': at, 'region': 1}


def floor(a, b, two=True, package='BioD_Test_100'):
    return {'kind': 'floor', 'package': package, 'class': 'ReachSpec', 'from': f'{package}:TheWorld.PersistentLevel.{a}',
            'to': f'{package}:TheWorld.PersistentLevel.{b}', 'twoWay': two}


# A corridor along +X every 2 m to 16 m, a door marker at 12 m, a side room off 4 m reached only one way (a drop into the corridor).
records = [node(f'N{i}', [i * 200.0, 0.0, 100.0]) for i in range(9)]
records[6] = node('Door6', [1200.0, 0.0, 100.0], cls='SFXDoorMarker')
names = [r['path'].split('.')[-1] for r in records]
records += [floor(names[i], names[i + 1]) for i in range(8)]
records += [node('Side', [400.0, 900.0, 100.0]), floor('Side', names[2], two=False)]
nav = reach.Nav(records)

# 1. The walk up to a stand point by the corridor's start: from the door marker (6-20 m up the floor preferred), along the floor.
stand = [60.0, 0.0, 100.0]
a = nav.approach(stand)
check(a is not None, 'an approach is found along the corridor')
if a:
    check(a['fromClass'] == 'SFXDoorMarker', f"the walk starts at the door marker (got {a['fromClass']})")
    check(abs(a['lengthM'] - 12.0) < 0.01, f"the walk is 12 m along the floor (got {a['lengthM']})")
    check(a['path'][0] == [1200.0, 0.0, 100.0] and a['path'][-1] == stand, 'the path runs from the door to the stand point')
    check(len(a['path']) == 5, f"a straight 12 m corridor thins to its ends and a waypoint every 3 m (got {len(a['path'])})")

# 2. A one-way drop: from the side room down into the corridor is a way; the corridor never walks up into the side room.
dist, _nxt = nav.to_goal(f'BioD_Test_100:TheWorld.PersistentLevel.{names[2]}')
check('BioD_Test_100:TheWorld.PersistentLevel.Side' in dist, 'the side room reaches the corridor by its drop')
dist, _nxt = nav.to_goal('BioD_Test_100:TheWorld.PersistentLevel.Side')
check(len(dist) == 1, 'nothing in the corridor walks up the drop into the side room')

# 3. No floor node near: no approach (the runner walks a straight line instead).
check(nav.approach([5000.0, 5000.0, 100.0]) is None, 'no approach far from every floor node')

# 4. The start a player reaches: a use with its place before a remote event, a touch before a bare start.
use = {'path': 'S1', 'package': 'BioD_Test_100', 'via': {'eventClass': 'SeqEvent_Used', 'originatorAt': [0, 0, 0], 'firstOp': 'TheWorld.Gate_0'}}
remote = {'path': 'S2', 'package': 'BioD_Test_100', 'via': {'eventClass': 'SeqEvent_RemoteEvent', 'firstOp': 'TheWorld.Gate_1'}}
touch = {'path': 'S3', 'package': 'BioD_Test_100', 'via': {'eventClass': 'SeqEvent_Touch', 'originatorAt': [1, 1, 1]}}
check(reach.reach_start([remote, use])['path'] == 'S1', 'a use is reached before a remote event')
check(reach.reach_start([remote, touch])['path'] == 'S3', 'a touch with its place before a remote event')
fires = reach.fires_of({'path': 'TheWorld.Seq.Start_0', 'package': 'BioD_Test_100', 'startClass': 'SFXSeqAct_StartConversation',
                        'via': {'firstOp': 'TheWorld.Seq.Gate_0', 'firstOpInput': 1, 'firstOpClass': 'SeqAct_Gate'}})
check([f['text'] for f in fires] == ['BioD_Test_100.TheWorld.Seq.Gate_0', 'BioD_Test_100.TheWorld.Seq.Start_0'],
      'the fires: the event\'s first action, then the start itself')
check(fires[0]['input'] == 1 and fires[1]['input'] == 0, "the first action's own input, the start's input 0")

# A used door and a used actor can reach the same dialogue through different gates.
binding = dict(package='BioD_Test_100', packageSha256='one', owner='World.Actor_2', ownerAt=[1, 2, 3], ownerTag='NPC')
door = dict(binding, path='Door.Start', via=dict(
    eventClass='SFXSeqEvt_SFXDoorInteraction', originator='Door_0', originatorAt=[300, 0, 0],
    firstOp='Door.Check', chain=[{'class': 'BioSeqAct_PMCheckState', 'plot': 0, 'out': 'False'},
                                 {'class': 'SeqAct_RandomSwitch', 'out': 'Link 2'}, {'op': 'Door.Start', 'input': 1}]))
actor = dict(binding, path='Talk.Start', via=dict(
    eventClass='BioSeqEvt_OnPlayerActivate', originator='Actor_2', originatorAt=[1, 2, 3],
    firstOp='Talk.Check', chain=[{'class': 'SeqCond_CompareBool', 'out': 'True'}, {'op': 'Talk.Start', 'input': 0}]))
aim = dict(engageHow='by A', engageKnown=True, start=[10, 5, 3],
           package='BioD_Test_100', owner=dict(tag='npc', level=[1, 2, 3]))
check(reach.reach_start([door, actor], aim) is actor, 'use the owner activation when aiming A at the owner')
check(reach.reach_start([door, actor]) is door, 'without a ledger aim keep the normal ranking')
check(reach.reach_start([door, actor], dict(aim, engageKnown=False)) is door, 'an unknown aim cannot redirect the start')
check(reach.reach_start([door, actor], dict(aim, owner=None)) is door, 'no owner evidence, no redirection')
check(reach.reach_start([door, actor], dict(aim, package='other')) is door, 'a stale ledger must not redirect the start')
check(reach.reach_start([door, actor, dict(actor, path='Talk.Other')], aim) is door, 'two actor starts stay unresolved')
for changed in [dict(packageSha256='two'), dict(package='BioD_Test_200'), dict(ownerAt=[3, 2, 1]),
                dict(owner='World.Other_2'), dict(via=dict(actor['via'], originator='Other_2'))]:
    check(reach.reach_start([door, dict(actor, **changed)], aim) is door, 'keep a different binding separate')
diag = reach.prerequisites(door)
check(diag['startInput'] == 1 and diag['plotChecks'] == [door['via']['chain'][0]]
      and len(diag['steps']) == 2, 'preserve false branches, plot zero, nonzero start input and intermediate steps')
check(not reach.prerequisites(actor)['plotChecks'], 'never join sibling branch gates')
check(reach.prerequisites(dict(actor, path='Other'))['startInput'] is None, 'do not infer a slot from an incomplete chain')

flagged = dict(actor, noGestures=True, via=dict(actor['via'], chain=[
    dict(actor['via']['chain'][0], storyBool=0), actor['via']['chain'][1]]))
diag = reach.prerequisites(flagged, {0: 0})
check(diag['noGestures'] and diag['assumptionConflicts'] == [0], 'direct bool branch contradicts hypothetical input')
check(not reach.prerequisites(flagged, {0: 1})['assumptionConflicts'], 'matching input agrees')
check(not reach.prerequisites(door, {0: 1})['assumptionConflicts'], 'state check index is not a direct story bool')
check(not reach.prerequisites(actor, {0: 0})['assumptionConflicts'], 'old scan missing bool source stays unresolved')
gates = dict(starting=[1, 0, 2, 3], nodes=[
    dict(conditional=4, fireConditional=False, conditionalParam=0, replies=[1]),
    dict(conditional=7, fireConditional=False, conditionalParam=1, replies=[2, 3]),
    dict(conditional=-1, ambient=True, replies=[]), dict(conditional=-1)])


def possible(flags):
    return [e['entry'] for e in reach.entry_scenarios(gates, flags) if e['possibleFirst']]


check(possible({}) == [1, 0, 2], 'unknown gates are possible until first unconditional start')
check(possible({7: 1, 4: 0}) == [1], 'authored list order beats numeric index')
check(possible({7: 0, 4: 0}) == [0], 'bool false condition passes')
check(possible({7: 0, 4: 1}) == [2], 'ambient fallback after both gates fail')
for args in [[], ['1=2'], ['1=0', '1=1'], ['1=0', '--assume-bool', '1=1']]:
    try:
        reach.preflight_cmd(['--game', 'LE2', '--scene', 'test', '--assume-bool'] + args)
    except SystemExit as e:
        check('assum' in str(e), 'bad gate inputs rejected before scanning')
    else:
        check(False, 'rejected bad gate inputs')
unknown = dict(starting=[-1, 0, 1], nodes=[dict(conditional=7, fireConditional=True, conditionalParam=1),
                                          dict(conditional=-1)])
cases = reach.entry_scenarios(unknown, {7: 0})
check([e['passes'] for e in cases] == [None, None, True] and all(e['possibleFirst'] for e in cases),
      'bad index and conditional function cannot be resolved by boolean assumptions')

# 5. The arrival: visible in a save, then a ride a run saw, then the map's own load before a save that only stands on the map.
saves = [{'id': 'save:a', 'save': 'a', 'map': 'test', 'location': [0, 0, 0], 'visible': ['biod_test_200'], 'loaded': [], 'learned': True},
         {'id': 'ride-1', 'save': 'b', 'route': ['mevr convo pick 1'], 'map': 'test', 'location': [0, 0, 0], 'visible': ['biod_test_100'],
          'loaded': ['biod_test_100'], 'learned': True},
         {'id': 'open', 'save': 'c', 'open': True, 'map': 'other', 'location': [0, 0, 0], 'visible': [], 'loaded': []}]
opens = [s for s in saves if s.get('open')]
test_row = dict(key='test', name='test_dlg', kind='stage', starts=[door, actor])
test_route = reach.route_of('LE2', test_row, saves, opens, {}, '.', None, {}, use_nav=False, engage=aim)
check(test_route['use'] == actor['ownerAt'] and test_route['start'] == actor['path']
      and test_route['fires'][0]['text'].endswith('Talk.Check')
      and test_route['prerequisites']['activatesOwner'], 'approach and fallback match the same start')
test_route = reach.route_of('LE2', test_row, saves, opens, {}, '.', None, {}, use_nav=False, engage=aim, near_scene=True)
check(test_route['start'] == door['path'], 'the near-scene diagnostic ignores the ledger aim')
got, how = reach.choose_arrival('BioD_Test_100', [0, 0, 0], saves, 'BioP_Test', opens)
check(got['id'] == 'ride-1' and how == 'seen', f'a ride a run saw stream the package (got {got["id"]}, {how})')
saves[0]['visible'] = ['biod_test_100']
got, how = reach.choose_arrival('BioD_Test_100', [0, 0, 0], saves, 'BioP_Test', opens)
check(got['id'] == 'ride-1' and how == 'seen', f'a ride a run measured before a save\'s own record (got {got["id"]}, {how})')
saves[1]['visible'] = []
got, how = reach.choose_arrival('BioD_Test_100', [0, 0, 0], saves, 'BioP_Test', opens)
check(got['id'] == 'save:a' and how == 'visible', f'else the save whose record draws it (got {got["id"]}, {how})')
saves[0]['measured'] = True
saves[0]['visible'] = []
got, how = reach.choose_arrival('BioD_Test_100', [0, 0, 0], saves, 'BioP_Test', opens)
check(how in ('loaded', 'open'), f'a save a run saw not draw it is no longer "visible" (got {got["id"]}, {how})')
got, how = reach.choose_arrival('BioD_Test_300', [0, 0, 0], saves, 'BioP_Test', opens)
check(how == 'open' and got['route'][-1] == 'open BioP_Test', f'a package no arrival streams: the map\'s own load (got {how})')
got, how = reach.choose_arrival('BioD_Elsewhere_100', [0, 0, 0], saves, None, [])
check(got is None and how == 'none', 'no save and no persistent level: no route')

# 6. A romance scene is never routed (the standing rule).
row = {'key': 'nortst_romance_d', 'name': 'nortst_romance_d.nortst_romance_d_dlg', 'kind': 'stage', 'hold': [], 'start': [], 'world': True,
       'starts': [{'path': 'TheWorld.S', 'package': 'BioD_NorTst_Rom_100', 'via': {'eventClass': 'SeqEvent_Used', 'originatorAt': [0, 0, 0]}}]}
r = reach.route_of('LE2', row, saves, opens, {'nortst': 'BioP_NorTst'}, '.', None, {}, use_nav=False)
check(r['reach'] == 'refused', f"a romance scene refused (got {r['reach']})")
check(bool(reach.ROMANCE.search('BioD_Tst_136RomPilot')) and bool(reach.ROMANCE.search('tst_relationship_02_h')),
      "a level named for a romance (…RomName) and a relationship scene are refused")
check(not reach.ROMANCE.search('BioD_Tst_200Roman') and not reach.ROMANCE.search('BioP_CitHub_Promenade'),
      'a word that only contains the letters (Roman, Promenade) is not')

# 7. A use with no navigation: a straight walk of 6 m to the stand point before the thing, facing it.
row = {'key': 'tst_talk_d', 'name': 'tst_talk_d.tst_talk_d_dlg', 'kind': 'free', 'hold': ['wheel'], 'start': [], 'world': True,
       'starts': [{'path': 'TheWorld.S', 'package': 'BioD_Test_100', 'ownerAt': [0, 0, 0], 'ownerYaw': 90.0,
                   'via': {'eventClass': 'BioSeqEvt_OnPlayerActivate', 'originatorAt': [0, 0, 0], 'originatorClass': 'BioPawn'}}]}
r = reach.route_of('LE2', row, saves, opens, {'test': 'BioP_Test'}, '.', None, {}, use_nav=False)
check(r['method'] == 'use' and r['approach']['from'] == 'line', 'a talk-to with no navigation: a straight walk')
check(abs(reach.flat(r['stand'], [0, 0, 0]) - reach.STAND_TALK) < 1.0, 'the stand point is the talk distance from the owner')
check(abs(((r['face'] - 270.0) + 180.0) % 360.0 - 180.0) < 1.0, f"the player faces the owner, who faces him (got {r['face']})")
check(r['engage'] == 'route', 'without a ledger row the route keeps its own stand')

# 7b. The ledger's engage place (research/117 section 6): the player stands where a player starts the scene. A scene the ledger
# starts `by A` 3 m before its owner: a use of the owner from the ledger's place; a fired start whose engage is the player's: the
# ledger's place too; a start that is not the player's (engageKnown false): the route's own guess.
row_fire = {'key': 'tst_fire_d', 'name': 'tst_fire_d.tst_fire_d_dlg', 'kind': 'stage', 'hold': [], 'start': [], 'world': True,
            'starts': [{'path': 'TheWorld.S', 'package': 'BioD_Test_100', 'ownerAt': [0, 0, 0], 'ownerYaw': 90.0,
                        'via': {'eventClass': 'SeqEvent_RemoteEvent'}}]}
r = reach.route_of('LE2', row, saves, opens, {'test': 'BioP_Test'}, '.', None, {}, use_nav=False,
                   engage={'start': [0.0, 300.0, 0.0], 'engageHow': 'by A', 'engageKnown': True})
check(r['engage'] == 'ledger' and r['engageHow'] == 'by A' and r['method'] == 'use', f"by A: a use from the ledger's place ({r.get('engage')}, {r['method']})")
check(reach.flat(r['stand'], [0, 300, 0]) < 1.0 and r['use'] == [0, 0, 0], f"stands at the ledger's start, using the owner (got {r['stand']})")
check(abs(((r['face'] - 270.0) + 180.0) % 360.0 - 180.0) < 1.0, f"faces the owner from there (got {r['face']})")
r = reach.route_of('LE2', row_fire, saves, opens, {'test': 'BioP_Test'}, '.', None, {}, use_nav=False,
                   engage={'start': [500.0, 0.0, 0.0], 'engageHow': 'before the stage', 'engageKnown': True})
check(r['engage'] == 'ledger' and r['method'] == 'fire' and reach.flat(r['stand'], [500, 0, 0]) < 1.0,
      f"a fired start the player's: the ledger's place, still fired ({r['method']}, {r['stand']})")
r = reach.route_of('LE2', row_fire, saves, opens, {'test': 'BioP_Test'}, '.', None, {}, use_nav=False,
                   engage={'start': [500.0, 0.0, 0.0], 'engageHow': "not the player's", 'engageKnown': False})
check(r['engage'] == 'route' and reach.flat(r['stand'], [500, 0, 0]) > 1.0, "a start not the player's keeps the route's stand")

# 8. The final mode (lane RUNS2): a begin line that says "shown in the world" and the presence rules sending it to the 3D screen
# a moment later is the 3D screen's; another conversation's line doesn't count; a load's screen at the begin stays as it is.
log = ['[08:39:05.165] [info] conversation world: conversation 7 (BioConversation tst_a_d.tst_a_dlg) begins: shown in the world, first person',
       '[08:39:05.500] [info] conversation world: conversation 7: no place for the player in this scene (absent: the presence rules at the '
       'opening; its people: X shown; the owner 284.0 m away, out of sight): on the 3D screen (worldAutoScreen = on)']
m = reach.final_mode(log)
check(m and not m['world'] and m['modeAtBegin'].startswith('shown in the world') and 'no place for the player' in m['mode'],
      f'a scene sent to the 3D screen after its begin is not first person: {m}')
held = reach.final_mode([log[0], log[1].replace('on the 3D screen (worldAutoScreen = on)', 'held in the world by hand (mevr convo world on)')])
check(held and held['world'], f'held by hand: first person: {held}')
other = reach.final_mode([log[0], log[1].replace('conversation 7:', 'conversation 8:')])
check(other and other['world'], "another conversation's screen line doesn't change it")
loaded = reach.final_mode(['[1] conversation world: conversation 3 (BioConversation b_d.b_dlg) begins: the game opened it around a load '
                           '(not 3 s on foot before it): left on the 3D screen'])
check(loaded and not loaded['world'], 'a load\'s 3D screen at the begin')
pick = reach.final_mode(['conversation world: conversation 2 (BioConversation z_d.z_dlg) begins: shown in the world, first person'] + log, 'tst_a')
check(pick and pick['serial'] == '7' and not pick['world'], f'the named conversation: {pick}')
check(reach.final_mode(['nothing here']) is None, 'nothing began: None')
held_for = ('conversation world: conversation 2 (BioConversation g_a_D.g_a_dlg) begins: none of its lines acts on the player (the '
            'presence table): held for the presence rules at the opening (worldNoPlace = presence: ...)')
over = reach.final_mode([held_for, 'conversation world: conversation 2: overheard where the player stands (a conversation that never '
                         'places Shepard, worldNoPlace = presence; the nearest shown 2.0 m away, in sight)'])
check(over and over['world'], f'a presence-table scene overheard: in the world: {over}')
check(not reach.final_mode([held_for])['world'], 'a presence-table scene not overheard: not in the world')

branches = reach._load('scene_branches', 'scene_branches.py')


def node(*links, flag=-1, param=1):
    return dict(conditional=flag, conditionalParam=param, fireConditional=False, replies=list(links))


def reply(*entries, kind='REPLY_STANDARD'):
    return dict(node(), entries=list(entries), type=kind)


graph = dict(starting=[0, 1, 2], nodes=[node(flag=8), node(0, 1, 2, flag=9), node(), node(3), node(), node()],
             replyNodes=[reply(3), reply(4), reply(1), reply(5, kind='REPLY_AUTOCONTINUE')])
graph['nodes'][1]['replyEdges'] = [dict(index=0, category='REPLY_CATEGORY_INVESTIGATE')]
walks = [(1, [(2, {1, 2})])]
plans = branches.plan(graph, {3, 4, 5}, walks)
best = plans['routes'][0]
check(best['target'] == 4 and best['picks'] == (1,) and best['tier'] == 'observed-cards',
      'prefer a known card over a larger unverified menu branch')
check(best['assumedBools'] == {8: 0, 9: 1}, 'first passing start requires earlier tests to fail')
check('loop' in plans['limits'] and plans['routes'][1]['picks'] == (0,)
      and plans['routes'][1]['gain'] == [3, 5] and plans['routes'][1]['tier'] == 'check-menu',
      'loop bounded, automatic reply skipped, topic left for a menu check')
check(all(p['tier'] != 'observed-cards' for p in branches.plan(graph, {3, 5}, walks)['routes']),
      'covered entries retire their recording plan')
menu = branches.plan(graph, {3}, [(1, [(0, {0}, True)])])
check(menu['routes'][0]['tier'] == 'check-menu', 'topic after navigation is not a main-wheel card')
direct = branches.plan(graph, {3}, [(1, [(0, {0, 1}, False)])])
check(direct['routes'][0]['tier'] == 'observed-cards', 'active wheel can offer an investigate category directly')
check('wheel-mismatch' in branches.plan(graph, {4}, [(1, [(44, {44})])])['limits'],
      'reject mismatched wheel evidence')
graph['replyNodes'][1].update(conditional=8, conditionalParam=1)
check(branches.plan(graph, {4}, walks)['unresolved'] == [4], 'conflicting reply requirement')
graph['nodes'][0]['fireConditional'] = True
check(branches.plan(graph, {3}, walks)['unresolved'] == [3], 'unknown earlier function blocks later opening')

print('scene-reach tests:', 'FAILED %d' % len(failures) if failures else 'all passed')
sys.exit(1 if failures else 0)
