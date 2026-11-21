# SPDX-License-Identifier: MIT
"""The scene actions' table (research/75-scene-actions.md): which scripted scenes the player performs with their own hands (the
drink at Purgatory's bar: the glass taken from the bar, brought to the lips), generated from the hands census (research/74), never
typed.

Reads the JSON lines `conversation-scan <BioGame> <out.jsonl> --hands-census --game LE2|LE3` writes (tools/conversation-scan/README.md
"Hands census"), classifies each scene with tools/hands-census.py's rule, and writes one row per scene of the kinds asked for (drink by
default) that the census rates high: the game, the level package, the matinee's path, the kind, whether it acts by default (only a
level matinee whose keys make sense: a conversation line's pause is unproven, research/74 section 9), the matinee's group that shows
the thing in the world (the glass on the bar), the props the matinee equips into Shepard's hand, and its keys (his first hand key,
the prop's equip, the action's effect, the put-down, the end).

  python tools/scene-actions.py table scratch/hands-census/le2.jsonl scratch/hands-census/le3.jsonl [--kinds drink] [--write]
      prints the rows; --write replaces src/core/vr/SceneActionTable.inc
  python tools/scene-actions.py show scratch/hands-census/le3.jsonl <text>   one scene's keys as the table reads them (a debug aid)

Tests: tests/SceneActionTableTests.py (ctest mevr-scene-action-table) regenerates tests/data/scene-actions-synthetic.inc from
synthetic scenes and compares. The scans are game data (keep them in scratch/); the table holds names and times only.
"""
import importlib.util
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TABLE = os.path.join(HERE, '..', 'src', 'core', 'vr', 'SceneActionTable.inc')

_spec = importlib.util.spec_from_file_location('hands_census', os.path.join(HERE, 'hands-census.py'))
hc = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(hc)

KIND_ENUM = {'drink': 'Drink', 'press': 'Press', 'take': 'Take', 'give': 'Give', 'salute': 'Salute', 'handshake': 'Handshake'}
GAMES = ('LE1', 'LE2', 'LE3')
LIQUID = re.compile(r'liquid|_drink$|contents?$', re.IGNORECASE)
SHOWS = re.compile(r'visib|togglehidden|toggle', re.IGNORECASE)


def shepard_prop_keys(shep):
    """[(time, prop, mesh, action, equip)] over Shepard's prop tracks, by time."""
    keys = []
    for g, t, how, s in shep:
        if t.get('class') == 'BioEvtSysTrackProp':
            keys.extend(k for k in hc.prop_keys(t) if isinstance(k[0], (int, float)))
    return sorted(keys, key=lambda k: k[0])


def prop_label(key):
    return key[1] or key[2]


def keys_of(scene, kind):
    """The action's keys from Shepard's tracks: {'handStart', 'equip', 'effect', 'putDown', 'end', 'handProps'}; None without a
    hand key."""
    shep = hc.shepard_tracks(scene)
    length = scene.get('length') or 0.0
    starts = [a for g, t, how, s in shep for n, a, b in hc.names_of(t, length)
              if not n.startswith('set:') and isinstance(a, (int, float)) and hc.word_kind(n) == kind]
    if not starts:
        return None
    hand_start = min(starts)
    props = shepard_prop_keys(shep)
    equips = [k for k in props if k[4] is True and k[0] >= hand_start - 0.5]
    equip = min((k[0] for k in equips), default=None)
    if equip is None:
        return {'handStart': hand_start, 'equip': None, 'effect': None, 'putDown': None, 'end': length, 'handProps': []}
    after = [k for k in props if k[0] > equip]
    liquid_off = [k[0] for k in after if k[4] is False and LIQUID.search(prop_label(k))]
    put_down = max((k[0] for k in after if k[4] is False and not LIQUID.search(prop_label(k))), default=None)
    if put_down is None:
        put_down = max((k[0] for k in after if k[4] is False), default=length)
    between = [k for k in after if k[0] <= put_down]
    empties = [k[0] for k in between if re.fullmatch(r'empty\w*', k[3] or '', re.IGNORECASE)]
    drinks = [k[0] for k in between if re.fullmatch(r'drink\w*', k[3] or '', re.IGNORECASE)]
    if liquid_off and min(liquid_off) <= put_down:
        effect = min(liquid_off)
    elif empties:
        effect = min(empties)
    elif drinks:
        effect = min(drinks)
    else:
        effect = (equip + put_down) / 2.0
    labels = []
    for k in props:
        if k[4] is True and prop_label(k) and prop_label(k) not in labels:
            labels.append(prop_label(k))
    return {'handStart': hand_start, 'equip': equip, 'effect': effect, 'putDown': put_down, 'end': length, 'handProps': labels}


def prop_group(scene, shep):
    """The group that shows the thing in the world (not Shepard's): a drink word in its name or bound tag, and a track that shows or
    hides it; the one named for what his hand takes (the glass, not the bottle) first."""
    mine = {id(g) for g, t, how, s in shep}
    held = {m.group(0).lower() for k in shepard_prop_keys(shep) for v in (k[1], k[2]) if v for m in [hc.DRINK_PROP.search(v)] if m}
    found = []
    for g in scene.get('groups', []):
        if id(g) in mine or g.get('class') == 'InterpGroupDirector':
            continue
        words = [g.get('name') or ''] + [str(b.get(k) or '') for b in g.get('bound', []) for k in ('m_sObjectTagToFind', 'tag', 'obj')]
        if not any(hc.DRINK_PROP.search(w) for w in words if w):
            continue
        classes = [t.get('class') or '' for t in g.get('tracks', [])]
        if not any(SHOWS.search(c) for c in classes):
            continue
        # A track that shows or hides the actor (visibility, toggle-hidden) over a particle toggle; the thing over its liquid or VFX.
        hides = any(re.search(r'visib|togglehidden', c, re.IGNORECASE) for c in classes)
        effect = any(re.search(r'liquid|vfx|fx$|particle', w, re.IGNORECASE) for w in words if w)
        same = any(h in w.lower() for h in held for w in words if w)
        found.append((not same, not hides, effect, g.get('name') or ''))
    return min(found)[3] if found else ''


def usable(k):
    t = [k.get(x) for x in ('handStart', 'equip', 'effect', 'putDown', 'end')]
    if any(not isinstance(v, (int, float)) or v < 0 for v in t):
        return False
    return t[0] < t[1] <= t[2] <= t[3] <= t[4]


def build_rows(scenes, kinds=('drink',), games=('LE2', 'LE3')):
    """The table's rows of read()'s scenes: dicts sorted by game, package and path."""
    rows = []
    for s in scenes:
        if s.get('game') not in games:
            continue
        f = hc.classify(s)
        if not f or f['kind'] not in kinds or f['confidence'] != 'high':
            continue
        k = keys_of(s, f['kind'])
        if k is None:
            continue
        level = not f['conversation']
        rows.append({
            'game': f['game'], 'package': f['package'] or '', 'path': f['path'] or '', 'kind': f['kind'],
            'enabled': bool(level and usable(k)), 'confidence': f['confidence'][0],
            'propGroup': prop_group(s, hc.shepard_tracks(s)) if level else '', 'handProps': k['handProps'][:4], 'keys': k,
            'line': not level,
        })
    rows.sort(key=lambda r: (r['game'], not r['enabled'], r['package'].lower(), r['path'].lower()))
    return rows


def cstr(text):
    return '"' + str(text).replace('\\', '\\\\').replace('"', '\\"') + '"'


def cfloat(v):
    if not isinstance(v, (int, float)):
        return '-1.0f'
    return f'{v:.3f}f'


def render(rows, source='tools/scene-actions.py table <scans>'):
    games = sorted({r['game'] for r in rows})
    out = [
        '// SPDX-License-Identifier: MIT',
        '// The scene actions\' table (vr::scene_action::Rows, core/vr/SceneAction.cpp; research/75-scene-actions.md): generated by',
        '// tools/scene-actions.py from the hands census\'s scans (research/74). Do not edit by hand: regenerate with',
        f'// `{source}`. One row per scene the census rates high of the kinds asked for; enabled only for a level matinee',
        '// whose keys make sense (a conversation line\'s pause is unproven). Fields: game, package, matinee, kind, enabled,',
        '// confidence, the world prop\'s group, the hand props, handStart, equip, effect, putDown, end (seconds).',
        f'// {len(rows)} rows ({", ".join(f"{g} {sum(1 for r in rows if r["game"] == g)}" for g in games)}; '
        f'{sum(1 for r in rows if r["enabled"])} enabled).',
        '// clang-format off',
        'inline constexpr Row kRows[] = {',
    ]
    for r in rows:
        k = r['keys']
        out.append('    {Game::%s, %s, %s, Kind::%s, %s, \'%s\', %s, %s, %s, %s, %s, %s, %s},%s' % (
            r['game'], cstr(r['package']), cstr(r['path']), KIND_ENUM[r['kind']], 'true' if r['enabled'] else 'false',
            r['confidence'], cstr(r['propGroup']), cstr('|'.join(r['handProps'])), cfloat(k.get('handStart')),
            cfloat(k.get('equip')), cfloat(k.get('effect')), cfloat(k.get('putDown')), cfloat(k.get('end')),
            '  // a conversation line' if r['line'] else ''))
    if not rows:
        out.append('    {Game::LE3, "", "", Kind::Drink, false, \'l\', "", "", -1.0f, -1.0f, -1.0f, -1.0f, -1.0f},  // (none)')
    out += ['};', '// clang-format on', '']
    return '\n'.join(out)


def table(argv):
    kinds, write, paths = ('drink',), False, []
    i = 0
    while i < len(argv):
        if argv[i] == '--kinds':
            kinds, i = tuple(argv[i + 1].split(',')), i + 2
        elif argv[i] == '--write':
            write, i = True, i + 1
        else:
            paths.append(argv[i])
            i += 1
    if not paths:
        print(__doc__)
        return 2
    scenes, uses, meta, dupes = hc.read(paths)
    rows = build_rows(scenes, kinds)
    text = render(rows, 'tools/scene-actions.py table <le2 and le3 scans> --write')
    if write:
        with open(TABLE, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write(text)
        print(f'wrote {os.path.normpath(TABLE)}: {len(rows)} rows, {sum(1 for r in rows if r["enabled"])} enabled')
    else:
        print(text)
    return 0


def show(argv):
    path, text = argv[0], argv[1]
    scenes, uses, meta, dupes = hc.read([path])
    for s in scenes:
        if text.lower() in ((s.get('package') or '') + '.' + (s.get('path') or '')).lower():
            f = hc.classify(s)
            if not f:
                continue
            k = keys_of(s, f['kind']) if f['kind'] in KIND_ENUM else None
            print(json.dumps({'package': s.get('package'), 'path': s.get('path'), 'kind': f['kind'], 'confidence': f['confidence'],
                              'keys': k, 'propGroup': prop_group(s, hc.shepard_tracks(s)),
                              'props': shepard_prop_keys(hc.shepard_tracks(s))}, indent=1))
    return 0


def main(argv):
    if len(argv) >= 2 and argv[1] == 'table':
        return table(argv[2:])
    if len(argv) >= 4 and argv[1] == 'show':
        return show(argv[2:])
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))
