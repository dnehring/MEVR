# SPDX-License-Identifier: MIT
"""tools/scene-coverage.py (research/114 section 10): each conversation's outcome from the mod's log lines, made up here in the
mod's wording: first person, flat then first (worldAfterLoad), first then flat (an acted-on line), flat with its reason, the
presence rules a moment after the begin (never first person), the world/screen loop counted once, seconds split at the switch."""
import importlib.util
import json
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('scene_coverage', os.path.join(HERE, '..', 'tools', 'scene-coverage.py'))
cov = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cov)
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print('FAILED:', what)


I = '[info] conversation world: conversation'
SEQ = f"""[10:00:00.000] {I} 1 (BioConversation a_d.a_d_dlg) begins: shown in the world, first person
[10:00:30.000] {I} 1 ends (the game left its conversation mode): source hooks so far
[10:01:00.000] {I} 2 (BioConversation b_d.b_dlg) begins: the game opened it around a load (not 3 s on foot before it): on the 3D screen until the world is settled (worldAfterLoad)
[10:01:02.000] {I} 2: the world is settled 2.0 s into it (the same world as on foot, nothing streaming, drawn 2.0 s): from the 3D screen into the world, first person (worldAfterLoad)
[10:01:12.000] {I} 2 ends (the game left its conversation mode)
[10:02:00.000] {I} 3 (BioConversation c_d.c_dlg) begins: shown in the world, first person
[10:02:08.000] {I} 3: an acted-on line at 8.0 s (entry 3): the rest on the 3D screen under a dip; Shepard to x; 1 of its people put back
[10:02:10.000] {I} 3 ends (the game left its conversation mode)
[10:03:00.000] {I} 4 (BioConversation d_d.d_dlg) begins: shown in the world, first person
[10:03:00.400] {I} 4: no place for the player in this scene (Shepard is far from the owner and out of its sight: the presence rules at the opening; its people: x; the owner 284.4 m away): on the 3D screen (worldAutoScreen = on)
[10:03:20.000] {I} 4 ends (the game left its conversation mode)
[10:04:00.000] {I} 5 (BioConversation e_d.e_dlg) begins: the game opened it around a load (not 3 s on foot before it): on the 3D screen until the world is settled (worldAfterLoad)
[10:04:02.000] {I} 5: the world is settled 2.0 s into it (the same world as on foot): from the 3D screen into the world, first person (worldAfterLoad)
[10:04:02.001] {I} 5: no place for the player in this scene (Shepard is far: the presence rules at the opening; the owner 284.4 m away): on the 3D screen (worldAutoScreen = on)
[10:04:02.008] {I} 5: the world is settled 2.0 s into it (the same world as on foot): from the 3D screen into the world, first person (worldAfterLoad)
[10:04:02.009] {I} 5: no place for the player in this scene (Shepard is far: the presence rules at the opening; the owner 284.4 m away): on the 3D screen (worldAutoScreen = on)
[10:04:10.000] {I} 5 ends (the game left its conversation mode)
[10:05:00.000] {I} 6 (BioConversation f_d.f_dlg) begins: the game opened it around a load (not 3 s on foot before it): on the 3D screen until the world is settled (worldAfterLoad)
[10:05:01.000] {I} 6: stays on the 3D screen: another world than the last one on foot (a save's load or a level change)
[10:05:09.000] {I} 6 ends (the game left its conversation mode)
[10:06:00.000] {I} 7 (BioConversation g_d.g_dlg) begins: shown in the world, first person
""".splitlines()
got = {c['key']: c for c in cov.parse(SEQ, 'LE2')}
check(got['a_d']['outcome'] == 'first person' and got['a_d']['seconds'] == 30 and got['a_d']['firstSeconds'] == 30, f"first person: {got['a_d']}")
check(got['b']['outcome'] == 'flat, then first' and got['b']['firstSeconds'] == 10 and got['b']['seconds'] == 12, f"flat then first: {got['b']}")
check(got['c']['outcome'] == 'first, then flat' and got['c']['why'] == 'an acted-on line' and got['c']['firstSeconds'] == 8,
      f"first then flat at an acted-on line: {got['c']}")
check(got['d']['outcome'] == 'flat' and got['d']['why'] == 'no place for the player in this scene' and got['d']['firstSeconds'] == 0,
      f"the presence rules 0.4 s in: never first person: {got['d']}")
check(got['e']['outcome'] == 'flat' and got['e']['firstSeconds'] == 0, f"the world/screen loop: flat, counted once: {got['e']}")
check(got['f']['outcome'] == 'flat' and got['f']['why'] == 'stays on the 3D screen: another world than the last one on foot',
      f"another world: flat with its reason (the 3D kept): {got['f']}")
check(not got['g']['ended'], 'a conversation with no end line is not ended')

# Liara's first meeting (ME2, 2026-12-04): the held part's end at the acted-on line is logged as an "ends", the conversation's
# own end 31 s later; "ends: the held facing" in between is neither.
LIARA = f"""[02:30:19.929] {I} 1 (BioConversation twrhub_liara_first_intro_d_d.twrhub_liara_first_intro_d_dlg) begins: shown in the world, first person
[02:30:39.770] {I} 1: an acted-on line: the rest on the 3D screen after 19.8 s; opening cut, walked 96 units
[02:30:39.770] {I} 1 ends (an acted-on line: the rest on the 3D screen): source hooks so far placement 19 calls 9 withheld
[02:30:39.774] {I} 1 ends: the held facing 1.0 deg, the controller's 95.4, the pawn's 0.0
[02:30:39.774] {I} 1: an acted-on line at 19.8 s (entry 4): the rest on the 3D screen under a dip
[02:31:11.255] {I} 1 ends (another conversation began): source hooks so far placement 30 calls 9 withheld
""".splitlines()
c = {c['key']: c for c in cov.parse(LIARA, 'LE2')}['twrhub_liara_first_intro_d']
check(c['outcome'] == 'first, then flat' and c['firstSeconds'] == 19.8 and c['seconds'] == 51.3,
      f"an acted-on line's end is the switch, not the end: {c}")

M = '[info] convo:'
ME1 = f"""[23:59:00.000] {M} conversation 9 began: BioConversation x_d.x_dlg (owner BioPawn_0, player P, stage S at (1, 2, 3)); shown in the world (first person)
[23:59:20.000] {M} at 20.0 s an acted-on line (entry 4): the rest on the 3D screen under a dip; Shepard at (1, 2)
[00:00:10.000] {M} conversation 9 ended (the game left its conversation mode) after 70.0 s: 2 shots
[00:01:00.000] {M} conversation 10 began: BioConversation y_d.y_dlg (owner BioPawn_1, player P, stage S at (1, 2, 3)); on the 3D screen (a set piece: research/59 "The scan")
[00:01:30.000] {M} conversation 10 ended (the game left its conversation mode) after 30.0 s
""".splitlines()
got = {c['key']: c for c in cov.parse(ME1, 'LE1')}
check(got['x']['outcome'] == 'first, then flat' and got['x']['seconds'] == 70 and got['x']['firstSeconds'] == 20,
      f"ME1: an acted-on line, past midnight: {got['x']}")
check(got['y']['outcome'] == 'flat' and got['y']['why'].startswith('on the 3D screen') and got['y']['seconds'] == 30,
      f"ME1: a set piece on the screen: {got['y']}")

t = cov.tally([dict(c, game='LE2', source='play') for c in cov.parse(SEQ, 'LE2') if c['ended']])
check(t['n'] == 6 and t['first'] == 3 and t['outcomes']['flat'] == 3, f'the tally: {t}')

# The archive: a log read twice files its conversations once.
folder = tempfile.mkdtemp(prefix='mevr-scene-coverage-')
try:
    archive = os.path.join(folder, 'outcomes.jsonl')
    log = os.path.join(folder, 'LE2MEVR.log')
    with open(log, 'w', encoding='utf-8') as f:
        f.write('\n'.join(SEQ) + '\n')
    cov.logs_of = lambda game, source: [(log, 'play')] if game == 'LE2' else []
    rows, filed = cov.harvest(['LE2'], 'all', archive)
    rows2, filed2 = cov.harvest(['LE2'], 'all', archive)
    check(filed == 6 and filed2 == 0 and len(rows2) == 6, f'filed once: {filed}, then {filed2}; {len(rows2)} rows')
    check(all(json.loads(l)['game'] == 'LE2' for l in open(archive, encoding='utf-8')), 'the archive rows carry their game')
finally:
    shutil.rmtree(folder, ignore_errors=True)

print(f"scene coverage tests: {'ok' if not failures else f'{len(failures)} FAILED'}")
sys.exit(1 if failures else 0)
