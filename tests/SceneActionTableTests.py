# SPDX-License-Identifier: MIT
"""Tests for tools/scene-actions.py (research/75-scene-actions.md, the scene actions' table): synthetic scenes written the way
`conversation-scan --hands-census` writes them (made-up names in the games' naming styles; no game data) become the table's rows;
the rendered table must equal tests/data/scene-actions-synthetic.inc (regenerate it with `--write-expected` after a deliberate
change), and the committed src/core/vr/SceneActionTable.inc must be the generator's output in form.
Run: python -I tests/SceneActionTableTests.py (ctest mevr-scene-action-table)."""
import importlib.util
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_actions', os.path.join(HERE, '..', 'tools', 'scene-actions.py'))
st = importlib.util.module_from_spec(spec)
spec.loader.exec_module(st)
EXPECTED = os.path.join(HERE, 'data', 'scene-actions-synthetic.inc')
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


def gesture(actor, *keys):
    return {'class': 'BioEvtSysTrackGesture', 'actor': actor, 'gestures': [{'t': t, 'nmGestureSet': 'HMM_Test', 'nmGestureAnim': a} for t, a in keys]}


def props(actor, *keys):
    """keys: (time, prop, mesh, action, equip)."""
    return {'class': 'BioEvtSysTrackProp', 'actor': actor, 'keyTimes': [k[0] for k in keys], 'keyCount': len(keys),
            'props': {'m_aPropKeys': [{'nmProp': k[1], 'pPropMesh': 'Pkg.' + k[2], 'nmAction': k[3] or 'None', 'bEquip': k[4]} for k in keys]}}


def scene(game, package, path, groups, length, conversation=False):
    return {'kind': 'scene', 'game': game, 'package': package, 'file': 'CookedPCConsole\\' + package + '.pcc', 'path': path,
            'sequence': path.rsplit('.', 1)[0], 'inConversation': conversation, 'length': length, 'groups': groups, 'siblings': [],
            'upstream': [], 'downstream': [], 'comment': None}


def player(*tracks, name='Player'):
    return {'class': 'InterpGroup', 'name': name, 'bound': [{'var': 'SeqVar_Player'}], 'tracks': list(tracks)}


def group(name, *tracks, tag=None):
    return {'class': 'InterpGroup', 'name': name, 'bound': [{'var': 'BioSeqVar_ObjectFindByTag', 'm_sObjectTagToFind': tag}] if tag else [],
            'tracks': [{'class': c} for c in tracks]}


SCENES = [
    # 1. ME3's shape: a glass and its liquid equipped together, the liquid off (the effect), the glass off later; the bar's glass a
    #    visibility group; two shots, the later put-down kept.
    scene('LE3', 'BioD_Test_100Bar', 'TheWorld.PersistentLevel.Main_Sequence.Drinking.SeqAct_Interp_0', [
        player(gesture('Player', (0.7, 'DP_LeanBar_HeadUp_Enter'), (3.9, 'DP_LeanBar_Drink')),
               props('Player', (4.4, 'Test_Glass', 'GlassTest02', '', True), (4.4, 'Test_Glass_Liquid', 'GlassTest02_Liquid_Drink', '', True),
                     (6.2, 'Test_Glass_Liquid', 'GlassTest02_Liquid_Drink', '', False), (7.1, 'Test_Glass', 'GlassTest02', '', False))),
        group('Glass', 'InterpTrackVisibility'),
        player(gesture('Player', (3.9, 'DP_LeanBar_Drink')), props('Player', (4.4, 'Test_Glass', 'GlassTest02', '', True), (8.5, 'Test_Glass', 'GlassTest02', '', False)), name='Player0'),
        group('Glass0', 'InterpTrackVisibility'),
    ], 10.8),
    # 2. ME2's shape: one prop whose actions say Full, Drink, Empty; the bottle hidden too (not the glass the hand takes).
    scene('LE2', 'BioD_Test_280Lounge', 'TheWorld.PersistentLevel.Main_Sequence.Drinks.SeqAct_Interp_3', [
        {'class': 'InterpGroup', 'name': 'Conversation', 'bound': [], 'tracks': [
            gesture('Player', (1.16, 'DP_LeanBar_Drink')),
            props('Player', (2.4, 'Glass', 'GlassShort_World', 'Full', True), (3.06, 'Glass', 'GlassShort_World', 'Drink', True),
                  (3.12, 'Glass', 'GlassShort_World', 'Empty', True), (5.14, 'Glass', 'GlassShort_World', 'Full', False))]},
        group('LiquidVFX', 'InterpTrackToggle', tag='test_glass_liquid'),
        group('Bottle_Red', 'InterpTrackMove', 'SFXInterpTrackToggleHidden'),
        group('Glass', 'InterpTrackMove', 'SFXInterpTrackToggleHidden', tag='test_glass'),
    ], 6.6),
    # 3. A conversation line with a drink: in the table, never enabled.
    scene('LE3', 'BioD_Test_Bar_LOC_INT', 'test_bar_d.Node_Data_Sequence.SeqAct_Interp_5', [
        {'class': 'InterpGroup', 'name': 'Conversation', 'tracks': [gesture('Player', (0.5, 'WI_Sit_Drink_En_Tw_V2')),
                                                                     props('Player', (0.9, 'Glass_Test', 'GlassShort01', '', True), (2.0, 'Glass_Test', 'GlassShort01', '', False))]}],
        4.0, conversation=True),
    # 4. A level drink without a prop key: in the table (its hand key), not enabled (no equip).
    scene('LE2', 'BioD_Test_300Club', 'TheWorld.PersistentLevel.Main_Sequence.Toast.SeqAct_Interp_1', [
        player(gesture('Player', (1.0, 'DP_Toast_Cheers')))], 3.0),
    # 5. Not a drink (a handshake), and an ME1 drink: neither in a drink table of the sequels.
    scene('LE3', 'BioD_Test_400Dock', 'TheWorld.PersistentLevel.Main_Sequence.Meet.SeqAct_Interp_2', [
        player(gesture('Player', (0.8, '2P_ShakeHand')))], 3.0),
    scene('LE1', 'BIOA_TEST00', 'TheWorld.PersistentLevel.Main_Sequence.Bar.SeqAct_Interp_0', [
        player(gesture('Player', (1.0, 'DP_LeanBar_Drink')), props('Player', (1.5, 'Glass', 'Glass01', '', True), (3.0, 'Glass', 'Glass01', '', False)))], 5.0),
]


def main():
    rows = st.build_rows(SCENES)
    by = {(r['game'], r['path']): r for r in rows}
    check(len(rows) == 4, f'four drink rows of the sequels: {[(r["game"], r["path"]) for r in rows]}')
    me3 = by.get(('LE3', 'TheWorld.PersistentLevel.Main_Sequence.Drinking.SeqAct_Interp_0'))
    check(me3 is not None and me3['enabled'], 'the bar drink acts by default')
    if me3:
        k = me3['keys']
        check((k['handStart'], k['equip'], k['effect'], k['putDown'], k['end']) == (3.9, 4.4, 6.2, 8.5, 10.8), f'ME3 keys: {k}')
        check(me3['propGroup'] == 'Glass', f'ME3 world prop group: {me3["propGroup"]}')
        check(me3['handProps'] == ['Test_Glass', 'Test_Glass_Liquid'], f'ME3 hand props: {me3["handProps"]}')
    me2 = by.get(('LE2', 'TheWorld.PersistentLevel.Main_Sequence.Drinks.SeqAct_Interp_3'))
    check(me2 is not None and me2['enabled'], 'the ME2 bar drink acts by default')
    if me2:
        k = me2['keys']
        check((k['handStart'], k['equip'], k['effect'], k['putDown']) == (1.16, 2.4, 3.12, 5.14), f'ME2 keys (the Empty action): {k}')
        check(me2['propGroup'] == 'Glass', f'ME2 world prop group (the glass, not the bottle or its liquid): {me2["propGroup"]}')
    line = by.get(('LE3', 'test_bar_d.Node_Data_Sequence.SeqAct_Interp_5'))
    check(line is not None and not line['enabled'] and line['line'], 'a conversation line is listed, off')
    toast = by.get(('LE2', 'TheWorld.PersistentLevel.Main_Sequence.Toast.SeqAct_Interp_1'))
    check(toast is not None and not toast['enabled'], 'a drink with no prop key is listed, off')
    text = st.render(rows, 'tools/scene-actions.py table <synthetic>')
    check(text.startswith('// SPDX-License-Identifier: MIT\n'), 'the table starts with its SPDX line')
    check(text.count('{Game::') == 4 and '// 4 rows (LE2 2, LE3 2; 2 enabled).' in text, 'the counts line')
    if '--write-expected' in sys.argv:
        with open(EXPECTED, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write(text)
        print('wrote', EXPECTED)
    else:
        with open(EXPECTED, encoding='utf-8') as fh:
            check(fh.read() == text, 'the synthetic table regenerates unchanged (tests/data/scene-actions-synthetic.inc)')
    # An empty table still compiles (one placeholder row, off).
    empty = st.render([], 'x')
    check('kRows[] = {' in empty and 'false' in empty, 'an empty table has its placeholder row')
    # The committed table is the generator's in form: its header, one row per line, the counts line agreeing with its rows.
    with open(st.TABLE, encoding='utf-8') as fh:
        table = fh.read()
    lines = [l for l in table.splitlines() if l.strip().startswith('{Game::')]
    m = re.search(r'// (\d+) rows \(.*; (\d+) enabled\)\.', table)
    check(table.startswith('// SPDX-License-Identifier: MIT\n') and 'generated by' in table, 'the committed table is generated')
    check(m is not None and int(m.group(1)) == len(lines), 'the committed table\'s row count')
    check(m is not None and int(m.group(2)) == sum(1 for l in lines if ', true, ' in l), 'the committed table\'s enabled count')
    row = re.compile(r'^    \{Game::LE[123], "[^"]*", "[^"]*", Kind::\w+, (true|false), \'[hml]\', "[^"]*", "[^"]*"(, -?\d+\.\d+f){5}\},')
    check(all(row.match(l) for l in lines), 'every committed row is in the generator\'s form')
    print('scene-actions table tests:', 'FAILED ' + str(len(failures)) if failures else 'ok')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
