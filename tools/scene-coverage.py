# SPDX-License-Identifier: MIT
"""How much of each game's dialogue the player sees in first person (research/114 section 10; the owner, 2026-12-04: "as many first
person experiences as possible ... I would rather have an 85% good first person than 100% quality in flat").

Reads the mod's own log lines for every conversation the game played in its conversation mode, from the player's own play (each
game's Logs\\LE?MEVR*.log) and from the script runs (every session's LE?MEVR*.log), and sorts each conversation by what the player
saw:

    first person          shown in the world from its opening to its end
    flat, then first      on the 3D screen at its opening, then into the world (worldAfterLoad: a conversation opened around a load)
    first, then flat      in the world, then the rest on the 3D screen (an acted-on line; the presence rules a moment in)
    flat                  on the 3D screen throughout, with the reason the mod gave

counted by conversation and by seconds (the time between a conversation's begin and its end, split at the switch). The game keeps
only its last two logs, so each read also files every conversation it finds into %LOCALAPPDATA%\\MEVR\\coverage\\outcomes.jsonl
(one line per conversation, keyed by the log's first line and the conversation's serial): the player's play accumulates there.

    python -I tools/scene-coverage.py [--games LE1,LE2,LE3] [--source play|runs|all] [--since 2026-12-04] [--top 15] [--json]
    python -I tools/scene-coverage.py --log <file> [--game LE2]     one log only, nothing filed

Identifiers and the mod's reasons only; no game text. Tests: tests/SceneCoverageTests.py (ctest mevr-scene-coverage).
"""
import argparse
import collections
import datetime
import glob
import json
import os
import re
import sys

GAMES = ('LE1', 'LE2', 'LE3')
GAME_DIR = r'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition\Game'
LOCAL = os.environ.get('LOCALAPPDATA', '')
ARCHIVE = os.path.join(LOCAL, 'MEVR', 'coverage', 'outcomes.jsonl')

CLOCK = re.compile(r'^\[(\d\d):(\d\d):(\d\d)\.(\d+)\]')
# The sequels (game/SequelConversationWorld).
SEQ_BEGIN = re.compile(r'conversation world: conversation (\d+) \((?:BioConversation )?(\S+?)\) begins: (.+)$')
SEQ_SCREEN = re.compile(r'conversation world: conversation (\d+): (.*?): (?:on the 3D screen|stays on the 3D screen)')
SEQ_STAYS = re.compile(r'conversation world: conversation (\d+): stays on the 3D screen: (.+)$')
SEQ_INTO = re.compile(r'conversation world: conversation (\d+): the world is settled .*from the 3D screen into the world')
SEQ_ACTED = re.compile(r'conversation world: conversation (\d+): an acted-on line at')
# The held part's end at an acted-on line is logged as an end too ("ends (an acted-on line: ...)"), the conversation's own end
# later ("ends (another conversation began)", "ends (the game left its conversation mode)"); "ends: the held facing" is neither.
SEQ_END = re.compile(r'conversation world: conversation (\d+) ends \((?!an acted-on line)')
SEQ_END_ACTED = re.compile(r'conversation world: conversation (\d+) ends \(an acted-on line')
# ME1 (game/ConversationWorld).
ME1_BEGIN = re.compile(r'convo: conversation (\d+) began: BioConversation (\S+) \(.*?\); (.+)$')
ME1_ACTED = re.compile(r'convo: at [\d.]+ s an acted-on line')
ME1_END = re.compile(r'convo: conversation (\d+) ended')


def clock_s(line):
    m = CLOCK.match(line)
    return int(m.group(1)) * 3600 + int(m.group(2)) * 60 + int(m.group(3)) + int(m.group(4)) / 10 ** len(m.group(4)) if m else None


def short(name):
    """The conversation's key: after the last dot, lower case (cw::ConversationKey keeps a trailing _d; so do we)."""
    k = name[name.rfind('.') + 1:].lower()
    return k[:-4] if k.endswith('_dlg') else k


def reason(text):
    """The mod's reason, its numbers taken out, so that like reasons count together."""
    text = re.sub(r'\(.*', '', text).strip(' :;,')
    text = re.sub(r'(?<![\w.])\d+(\.\d+)?(?!D\b)', 'N', text)   # keeps "3D"
    return text[:90]


def parse(lines, game):
    """[{key, serial, outcome, why, seconds, firstSeconds, ended}] for each conversation the log begins, in order."""
    out = []
    open_ = {}
    t_prev = None
    day = 0.0

    def now(line):
        nonlocal t_prev, day
        t = clock_s(line)
        if t is None:
            return None
        if t_prev is not None and t + day < t_prev - 3600:  # past midnight
            day += 86400
        t_prev = t + day
        return t_prev

    for line in lines:
        t = now(line)
        if game == 'LE1':
            m = ME1_BEGIN.search(line)
            if m:
                c = {'key': short(m.group(2)), 'serial': m.group(1), 'start': t, 'switch': None, 'end': None,
                     'first': 'shown in the world' in m.group(3)}
                c['why'] = '' if c['first'] else reason(m.group(3))
                c['outcome'] = 'first person' if c['first'] else 'flat'
                open_[m.group(1)] = c
                out.append(c)
                continue
            if ME1_ACTED.search(line):
                last = next((c for c in reversed(out) if c['end'] is None), None)
                if last and last['outcome'] == 'first person':
                    last['outcome'], last['why'], last['switch'] = 'first, then flat', 'an acted-on line', t
                continue
            m = ME1_END.search(line)
            if m and m.group(1) in open_:
                open_.pop(m.group(1))['end'] = t
            continue
        m = SEQ_BEGIN.search(line)
        if m:
            mode = m.group(3)
            c = {'key': short(m.group(2)), 'serial': m.group(1), 'start': t, 'switch': None, 'end': None}
            if 'shown in the world' in mode:
                c['outcome'], c['why'] = 'first person', ''
            else:
                c['outcome'], c['why'] = 'flat', reason(mode)
            open_[m.group(1)] = c
            out.append(c)
            continue
        m = SEQ_INTO.search(line)
        if m and m.group(1) in open_:
            c = open_[m.group(1)]
            if c['outcome'] == 'flat' and c['switch'] is None:  # the first handover only (a world/screen loop logs it every tick)
                c['outcome'], c['switch'] = 'flat, then first', t
            continue
        m = SEQ_ACTED.search(line) or SEQ_END_ACTED.search(line)
        if m and m.group(1) in open_:
            c = open_[m.group(1)]
            if c['outcome'] == 'first person':
                c['outcome'], c['why'], c['switch'] = 'first, then flat', 'an acted-on line', t
            continue
        m = SEQ_STAYS.search(line)
        if m and m.group(1) in open_:
            c = open_[m.group(1)]
            if c['outcome'] == 'flat':
                c['why'] = reason('stays on the 3D screen: ' + m.group(2))
            continue
        m = SEQ_SCREEN.search(line)
        if m and m.group(1) in open_:
            c = open_[m.group(1)]
            why = reason(m.group(2))
            if c['outcome'] == 'first person':
                # The presence rules at the opening (a moment after the begin line): never played first person.
                quick = c['start'] is not None and t is not None and t - c['start'] < 3.0
                c['outcome'], c['why'], c['switch'] = ('flat', why, None) if quick else ('first, then flat', why, t)
            elif c['outcome'] == 'flat, then first':
                # Handed into the world, then sent back (the presence rules): flat after all, the loop counted once.
                c['outcome'], c['why'], c['switch'] = 'flat', why, None
            continue
        m = SEQ_END.search(line)
        if m and m.group(1) in open_:
            open_.pop(m.group(1))['end'] = t
    for c in out:
        span = (c['end'] - c['start']) if c['start'] is not None and c['end'] is not None else 0.0
        first = {'first person': span, 'flat': 0.0}.get(c['outcome'])
        if first is None:
            cut = (c['switch'] - c['start']) if c['switch'] is not None and c['start'] is not None else 0.0
            first = span - cut if c['outcome'] == 'flat, then first' else cut
        c['seconds'] = round(max(span, 0.0), 1)
        c['firstSeconds'] = round(min(max(first, 0.0), max(span, 0.0)), 1)
        c['ended'] = c['end'] is not None
        for k in ('start', 'switch', 'end'):
            c.pop(k, None)
    return out


def run_lock_held():
    """A script run holds the game (tools/le2-halcyon-run/run-lock.ps1): the game folder's log is that run's, not the player's."""
    return os.path.exists(os.path.join(LOCAL, 'MEVR', 'game-run.lock'))


def logs_of(game, source):
    """The logs to read, the script runs' first: a session keeps a copy of the game folder's log, and a log is filed under the
    first source it is read from. The game folder's while a run holds the lock is that run's: left until its session keeps it."""
    n = game[-1]
    play = [] if run_lock_held() else glob.glob(os.path.join(GAME_DIR, f'ME{n}', 'Binaries', 'Win64', 'Logs', f'LE{n}MEVR*.log'))
    runs = glob.glob(os.path.join(LOCAL, 'MEVR', 'sessions', '**', f'LE{n}MEVR*.log'), recursive=True)
    return ([(p, 'runs') for p in runs] if source in ('runs', 'all') else []) + ([(p, 'play') for p in play] if source in ('play', 'all') else [])


def log_id(path):
    """A log's identity: its first timestamped line (the game rewrites LE?MEVR.log at each launch and shifts it to .prev)."""
    try:
        with open(path, encoding='utf-8', errors='replace') as f:
            for i, line in enumerate(f):
                if CLOCK.match(line):
                    return f'{os.path.getmtime(path) // 86400:.0f}:{line[:160].strip()}' if i < 50 else None
    except OSError:
        return None
    return None


def harvest(games, source, archive=ARCHIVE):
    """Every conversation of the logs, filed into the archive (new ones appended), then every row of the archive for these games."""
    have = {}
    if os.path.exists(archive):
        for line in open(archive, encoding='utf-8'):
            try:
                r = json.loads(line)
            except ValueError:
                continue
            have[(r['log'], r['serial'])] = r
    new = []
    for game in games:
        for path, src in logs_of(game, 'all'):
            lid = log_id(path)
            if lid is None:
                continue
            with open(path, encoding='utf-8', errors='replace') as f:
                found = parse(f, game)
            mtime = datetime.datetime.fromtimestamp(os.path.getmtime(path)).isoformat(timespec='seconds')
            for c in found:
                if not c['ended']:
                    continue  # still running, or the game went away: filed once it ends (or never)
                row = dict(c, game=game, source=src, log=lid, when=mtime)
                if (lid, c['serial']) not in have:
                    have[(lid, c['serial'])] = row
                    new.append(row)
    if new and archive:
        os.makedirs(os.path.dirname(archive), exist_ok=True)
        with open(archive, 'a', encoding='utf-8', newline='\n') as f:
            for r in new:
                f.write(json.dumps(r) + '\n')
    rows = [r for r in have.values() if r['game'] in games and (source == 'all' or r['source'] == source)]
    return rows, len(new)


def tally(rows):
    """{'n', 'first', 'seconds', 'firstSeconds', 'outcomes': Counter, 'flatWhy': Counter, 'flatKeys': Counter}."""
    t = {'n': len(rows), 'outcomes': collections.Counter(r['outcome'] for r in rows), 'seconds': sum(r['seconds'] for r in rows),
         'firstSeconds': sum(r['firstSeconds'] for r in rows), 'flatWhy': collections.Counter(), 'flatKeys': collections.Counter()}
    t['first'] = t['outcomes']['first person'] + t['outcomes']['flat, then first'] + t['outcomes']['first, then flat']
    for r in rows:
        if r['outcome'] != 'first person':
            t['flatWhy'][f"{r['outcome']}: {r['why'] or '-'}"] += 1
            t['flatKeys'][r['key']] += 1
    return t


def pct(a, b):
    return f'{round(100 * a / b)}%' if b else '-'


def report(rows, games, top=15):
    lines = []
    for game in games:
        for src, label in (('play', 'your play'), ('runs', 'script runs')):
            rs = [r for r in rows if r['game'] == game and r['source'] == src]
            if not rs:
                continue
            t = tally(rs)
            o = t['outcomes']
            lines.append(f"{game} {label}: {t['n']} conversations, first person in {t['first']} ({pct(t['first'], t['n'])}): "
                         f"throughout {o['first person']}, flat then first {o['flat, then first']}, first then flat "
                         f"{o['first, then flat']}, flat {o['flat']}; by time {pct(t['firstSeconds'], t['seconds'])} of "
                         f"{t['seconds'] / 60:.0f} min in first person")
            for why, n in t['flatWhy'].most_common(top):
                lines.append(f"    {n:4}  {why}")
            if src == 'play' and t['flatKeys']:
                lines.append('    not first person throughout: ' + ', '.join(f'{k} ({n})' if n > 1 else k
                                                                           for k, n in t['flatKeys'].most_common(top)))
    return lines


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--games', default='LE1,LE2,LE3')
    ap.add_argument('--source', default='all', choices=('play', 'runs', 'all'))
    ap.add_argument('--since', help='only conversations whose log was written since this date (YYYY-MM-DD)')
    ap.add_argument('--top', type=int, default=15)
    ap.add_argument('--json', action='store_true')
    ap.add_argument('--log', help='one log only (nothing filed)')
    ap.add_argument('--game', default='LE2', help='with --log: its game')
    ap.add_argument('--archive', default=ARCHIVE)
    a = ap.parse_args(argv)
    games = [g for g in GAMES if g in a.games.upper().replace(' ', '').split(',')]
    if a.log:
        with open(a.log, encoding='utf-8', errors='replace') as f:
            rows = [dict(c, game=a.game.upper(), source='play') for c in parse(f, a.game.upper())]
        games, filed = [a.game.upper()], 0
    else:
        rows, filed = harvest(games, a.source, a.archive)
    if a.since:
        rows = [r for r in rows if r.get('when', '9999') >= a.since]
    if a.json:
        print(json.dumps({g: {s: {k: (dict(v) if isinstance(v, collections.Counter) else v) for k, v in
                                  tally([r for r in rows if r['game'] == g and r['source'] == s]).items()}
                              for s in ('play', 'runs')} for g in games}, indent=1))
        return 0
    print('\n'.join(report(rows, games, a.top)) or 'no conversations in the logs')
    if not a.log:
        print(f'({filed} new conversation(s) filed into {a.archive})')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
