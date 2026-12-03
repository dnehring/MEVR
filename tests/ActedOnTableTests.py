# SPDX-License-Identifier: MIT
"""Tests for tools/acted-on-scenes.py (research/76-no-authored-shepard.md section 9, the scenes where someone acts on Shepard):
synthetic scenes written the way `conversation-scan --hands-census` writes them (made-up names in the games' naming styles; no game
data) become the table's rows; the rendered table must equal tests/data/acted-on-synthetic.inc (regenerate it with
`--write-expected` after a deliberate change), and the committed src/core/vr/ActedOnTable.inc must be the generator's output in form.
Run: python -I tests/ActedOnTableTests.py (ctest mevr-acted-on-table)."""
import importlib.util
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('acted_on', os.path.join(HERE, '..', 'tools', 'acted-on-scenes.py'))
ao = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ao)
EXPECTED = os.path.join(HERE, 'data', 'acted-on-synthetic.inc')
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


def gesture(actor, *keys):
    return {'class': 'BioEvtSysTrackGesture', 'actor': actor, 'gestures': [{'t': t, 'nmGestureSet': 'HMM_Test', 'nmGestureAnim': a} for t, a in keys]}


def scene(game, package, path, groups, length=4.0):
    conversation = '.Node_Data_Sequence.' in path
    return {'kind': 'scene', 'game': game, 'package': package, 'file': 'CookedPCConsole\\' + package + '.pcc', 'path': path,
            'sequence': path.rsplit('.', 1)[0], 'inConversation': conversation, 'length': length, 'groups': groups, 'siblings': [],
            'upstream': [], 'downstream': [], 'comment': None}


def player(*tracks):
    return {'class': 'InterpGroup', 'name': 'Player', 'bound': [{'var': 'SeqVar_Player'}], 'tracks': list(tracks)}


def conversation(*tracks):
    return {'class': 'InterpGroup', 'name': 'Conversation', 'bound': [], 'tracks': list(tracks)}


SCENES = [
    # 1. ME2: a conversation line with a kiss on Shepard (a Player track) and the partner's own: the conversation is listed.
    scene('LE2', 'BioD_Test_100Cabin_LOC_INT', 'test_romance_D.Node_Data_Sequence.SeqAct_Interp_4', [
        conversation(gesture('Player', (0.5, '2P_Kissing_Male_Female_A_Idle')), gesture('hench_test', (0.5, '2P_Kissing_Male_Female_A_Idle')))]),
    # 2. ME2: another line of the same conversation, a punch: still one conversation.
    scene('LE2', 'BioD_Test_100Cabin_LOC_INT', 'test_romance_D.Node_Data_Sequence.SeqAct_Interp_9', [
        conversation(gesture('Player', (0.2, '2P_PunchFace_Shep')))]),
    # 3. ME2: a line of another conversation where he only talks: not listed.
    scene('LE2', 'BioD_Test_100Cabin_LOC_INT', 'test_chat_D.Node_Data_Sequence.SeqAct_Interp_1', [
        conversation(gesture('Player', (0.2, 'DL_HandLeft')))]),
    # 4. ME3: a level matinee holding hands: listed by package and path.
    scene('LE3', 'BioD_Test_405Engine', 'TheWorld.PersistentLevel.Main_Sequence.Test.SeqAct_Interp_43', [
        player(gesture('Player', (1.0, '2P_HoldHand_A_Enter'), (2.0, '2P_HoldHand_A_Idle')))]),
    # 5. ME3: a level drink (a scene action's kind): not listed.
    scene('LE3', 'BioD_Test_100Bar', 'TheWorld.PersistentLevel.Main_Sequence.Drinking.SeqAct_Interp_0', [
        player(gesture('Player', (3.9, 'DP_LeanBar_Drink')))]),
    # 6. ME1: a line whose conversation's sequence is "<name>_N" with a damage gesture on him: the key drops the _N.
    scene('LE1', 'BIOA_TEST20_LOC_INT', 'test20_fight_N.Node_Data_Sequence.SeqAct_Interp_2', [
        conversation(gesture('Player', (0.3, 'DG_Stomach')))]),
]


def node(record, node_id):
    """A line scene's upstream conversation node (the scan's BioSeqEvt_ConvNode ID)."""
    record['upstream'] = [{'class': 'BioSeqEvt_ConvNode', 'node': node_id}]
    return record


# The lines by node: the romance's kiss is entry 1's line (node 501), its punch reply 0's (node 610); the ME1 fight's line has no node
# the conversation knows (its conversation whole on the screen).
node(SCENES[0], 501)
node(SCENES[1], 610)
node(SCENES[5], 999)
CONVERSATIONS = {
    ('LE2', 'test_romance'): [{'kind': 'conversation', 'game': 'LE2', 'path': 'test_romance_D.test_romance_dlg',
                               'entryIds': [500, 501, 502], 'replyIds': [610, 611]}],
    ('LE1', 'test20_fight'): [{'kind': 'conversation', 'game': 'LE1', 'path': 'test20_fight_N.test20_fight_dlg',
                               'entryIds': [700], 'replyIds': [701]}],
}


def main():
    table = ao.build(SCENES, CONVERSATIONS)
    check(table['lines'] == [('LE1', 'test20_fight', -1, -1), ('LE2', 'test_romance', -1, 0), ('LE2', 'test_romance', 1, -1)],
          f'the lines by node: {table["lines"]}')
    check(table['stats']['LE1']['unplaced'] == 1 and table['stats']['LE1']['whole'] == 1 and table['stats']['LE2']['unplaced'] == 0,
          f'the unplaced lines: {table["stats"]}')
    check(ao.build(SCENES)['lines'][1:] == [('LE2', 'test_romance', -1, -1)], 'no conversation records: every line whole')
    check(table['conversations']['LE2'] == ['test_romance'], f'ME2 conversations: {table["conversations"]["LE2"]}')
    check(table['conversations']['LE1'] == ['test20_fight'], f'ME1 conversations (the _N dropped): {table["conversations"]["LE1"]}')
    check(table['conversations']['LE3'] == [], f'ME3 conversations: {table["conversations"]["LE3"]}')
    check(table['matinees'] == [('LE3', 'BioD_Test_405Engine', 'TheWorld.PersistentLevel.Main_Sequence.Test.SeqAct_Interp_43')],
          f'matinees: {table["matinees"]}')
    check(table['stats']['LE2']['lines'] == 2 and table['stats']['LE2']['linesAlone'] == 1, f'ME2 stats: {table["stats"]["LE2"]}')
    check(ao.conversation_key('BioD_X.test_romance_d_D') == 'test_romance_d' and ao.conversation_key('a.b_dlg') == 'b',
          'the key is cw::ConversationKey\'s (one suffix)')
    text = ao.render(table, 'tools/acted-on-scenes.py table <synthetic>')
    check(text.startswith('// SPDX-License-Identifier: MIT\n'), 'the table starts with its SPDX line')
    check('kActedOnConversationsLe3[] = {\n    "",  // (none)' in text, 'an empty game block has its placeholder')
    if '--write-expected' in sys.argv:
        with open(EXPECTED, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write(text)
        print('wrote', EXPECTED)
    else:
        with open(EXPECTED, encoding='utf-8') as fh:
            check(fh.read() == text, 'the synthetic table regenerates unchanged (tests/data/acted-on-synthetic.inc)')
    # The committed table is the generator's in form: its header, its blocks sorted (binary search), its counts line agreeing.
    with open(ao.TABLE, encoding='utf-8') as fh:
        committed = fh.read()
    check(committed.startswith('// SPDX-License-Identifier: MIT\n') and 'generated by tools/acted-on-scenes.py' in committed,
          'the committed table is generated')
    for g in ao.GAMES:
        m = re.search(r'kActedOnConversations' + g.capitalize() + r'\[\] = \{\n(.*?)\n\};', committed, re.S)
        keys = re.findall(r'^    "([^"]*)",', m.group(1), re.M) if m else None
        check(keys is not None and keys == sorted(keys), f'{g}: the conversations block is sorted')
        c = re.search(g + r' (\d+) conversations \((\d+) lines\), (\d+) level matinees', committed)
        check(c is not None and keys is not None and int(c.group(1)) == len([k for k in keys if k]), f'{g}: the conversation count')
        rows = re.findall(r'^    \{' + g[2] + r', "[^"]+", "[^"]+"\},$', committed, re.M)
        check(c is not None and int(c.group(3)) == len(rows), f'{g}: the matinee count')
    # The lines block: sorted by (game, conversation, entry, reply) as cw::ActedOnLineAt's equal_range needs, every conversation listed.
    m = re.search(r'kActedOnLines\[\] = \{\n(.*?)\n\};', committed, re.S)
    lines = [(int(a), k, int(e), int(r)) for a, k, e, r in re.findall(r'^    \{(\d), "([^"]+)", (-?\d+), (-?\d+)\},$', m.group(1), re.M)] if m else []
    check(bool(lines) and lines == sorted(lines), 'the lines block is sorted')
    for g in ao.GAMES:
        m = re.search(r'kActedOnConversations' + g.capitalize() + r'\[\] = \{\n(.*?)\n\};', committed, re.S)
        keys = set(re.findall(r'^    "([^"]+)",', m.group(1), re.M)) if m else set()
        check(keys == {k for a, k, e, r in lines if a == int(g[2])}, f'{g}: every listed conversation has its lines')
    print('acted-on table tests:', 'FAILED ' + str(len(failures)) if failures else 'ok')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
