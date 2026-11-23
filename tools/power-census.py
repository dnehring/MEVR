# SPDX-License-Identifier: MIT
"""Sort the three games' powers by how they attack (research/86).

Reads `conversation-scan --power-census` output (scratch/power-census/le{1,2,3}.jsonl: game data, never committed) and
prints, per game, every biotic and tech power family the player or a squadmate can use: its in-game name, how it is
aimed and delivered, its numbers per rank, its evolutions and the effects it plays.

    python tools/power-census.py families le2 [--all] [--json out.json]
    python tools/power-census.py families le3
    python tools/power-census.py families le1
    python tools/power-census.py show le3 SFXPowerCustomAction_Warp

The output names game data (class and asset paths, numbers, power names): keep what it writes in scratch\\.
"""
import argparse
import collections
import json
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'scratch', 'power-census')


class Census:
    def __init__(self, game, path=None):
        self.game = game
        self.classes, self.defaults, self.strings, self.config, self.tables = {}, {}, {}, {}, {}
        with open(path or os.path.join(ROOT, game + '.jsonl'), encoding='utf-8') as f:
            for line in f:
                r = json.loads(line)
                k = r['kind']
                if k == 'class':
                    self.classes.setdefault(r['name'], r)
                elif k == 'default':
                    # The census writes every package's copy; keep the fullest (a level's copy can be cut down).
                    old = self.defaults.get(r['class'])
                    if old is None or len(r['props']) > len(old['props']):
                        self.defaults[r['class']] = r
                elif k == 'string':
                    self.strings[r['id']] = r['text']
                elif k == 'config':
                    self.config.setdefault(r['section'].lower(), {}).update(r['props'])
                elif k == '2da':
                    self.tables.setdefault(r['name'], r)

    def chain(self, c):
        out = []
        while c in self.classes and len(out) < 30:
            out.append(c)
            c = self.classes[c]['super']
        return out

    def prop(self, c, key):
        for k in self.chain(c):
            d = self.defaults.get(k)
            if d and key in d['props']:
                return d['props'][key]
        return None

    def text(self, v):
        """A string reference's text; a text that is itself `$<id>` (the talk table's redirect) is followed."""
        for _ in range(4):
            if not v:
                return ''
            m = re.match(r'\$(\d+)$', v.strip())
            if not m:
                return v
            v = self.strings.get(int(m.group(1)), '')
        return v

    def cfg(self, c, key):
        """ME3: the config value of a class or the nearest ancestor that sets it."""
        for k in self.chain(c):
            for module in ('sfxgamecontent', 'sfxgame', 'sfxgamecontentdlc_exp_pack001', 'sfxgamecontentdlc_exp_pack002',
                           'sfxgamecontentdlc_exp_pack003', 'sfxgamecontentdlc_exp_pack003_base', 'sfxgamecontentdlc_con_mp1',
                           'sfxgamecontentdlc_cen_mp1', 'sfxgamecontentdlc_con_end', 'sfxgamecontentdlc_shared'):
                sec = self.config.get(module + '.' + k.lower())
                if sec and key.lower() in sec:
                    return ';'.join(sec[key.lower()])
            for name, sec in self.config.items():
                if name.endswith('.' + k.lower()) and key.lower() in sec:
                    return ';'.join(sec[key.lower()])
        return None


def base_value(v):
    """`(BaseValue=250.f,RankBonuses[2]=0.2f)` or a default's `{..., BaseValue=250, ...}` -> '250 (+20% r3)'."""
    if not v:
        return ''
    m = re.search(r'BaseValue=([-\d.]+)f?', v)
    if not m:
        return v.strip().rstrip('f')
    out = m.group(1).rstrip('.')
    bonuses = re.findall(r'RankBonuses\[(\d)\]=([-\d.]+)f?', v)
    if bonuses:
        out += ' (' + ', '.join(f'r{int(i) + 1} {float(b):+g}' for i, b in bonuses) + ')'
    f = re.search(r'Formula=(\w+)', v)
    if f and f.group(1) not in ('Normal',):
        out += ' ' + f.group(1)
    return out


def short(path):
    return path.split('.')[-1] if path else ''


def family_root(census, name, base):
    """The family's first class below `base` (SFXPower_Warp for SFXPower_Warp_Heavy_Player)."""
    ch = census.chain(name)
    if base not in ch:
        return None
    i = ch.index(base)
    return ch[i - 1] if i >= 1 else None


# ---- ME2 -------------------------------------------------------------------------------------------------------------
LE2_FIELDS = ['PowerType', 'CapabilityType', 'bSingleTarget', 'ImpactRadius', 'Damage', 'Force', 'EffectDuration',
              'MaximumRange', 'CooldownTime', 'CastingTime']


def le2_families(c, show_all):
    fams = collections.defaultdict(list)
    for n in c.classes:
        ch = c.chain(n)
        if 'SFXPower' not in ch[1:]:
            continue
        # The family is the first class below SFXPower that is a power of its own (named): SFXPower_Barrier, not the
        # unnamed SFXPower_DefensiveShieldBase it shares with Fortification and the shield boosts.
        below = ch[:ch.index('SFXPower')]
        named = [k for k in reversed(below) if c.text(c.prop(k, 'DisplayName'))]
        root = named[0] if named else below[-1]
        if 'Passive' in root:
            continue
        fams[root].append(n)
    out = []
    for root, members in sorted(fams.items()):
        disc = c.prop(root, 'Discipline') or ''
        if not show_all and disc not in ('BIO_CAPMODE_BIOTICS', 'BIO_CAPMODE_TECH'):
            continue
        entry = {'family': root, 'name': c.text(c.prop(root, 'DisplayName')), 'discipline': disc.replace('BIO_CAPMODE_', '').lower(),
                 'script': short(c.prop(root, 'PowerScriptClass')), 'vfx': c.prop(root, 'VFX') or '',
                 'fields': {k: c.prop(root, k) for k in LE2_FIELDS}, 'members': []}
        for m in sorted(members):
            entry['members'].append({'class': m, 'name': c.text(c.prop(m, 'DisplayName')),
                                     'evolved': [short(c.prop(m, 'EvolvedPowerClass1')), short(c.prop(m, 'EvolvedPowerClass2'))],
                                     'diff': {k: c.prop(m, k) for k in LE2_FIELDS if c.prop(m, k) != entry['fields'][k]}})
        sdef = c.defaults.get(entry['script'])
        entry['scriptProps'] = sdef['props'] if sdef else {}
        out.append(entry)
    return out


# ---- ME3 -------------------------------------------------------------------------------------------------------------
LE3_CONFIG = ['damage', 'force', 'radius', 'impactradius', 'effectduration', 'duration', 'projectilespeed', 'maximumrange',
              'maximumimpacttargets', 'cooldowntime', 'instantdamagepercent', 'detonationradius', 'chainradius', 'numbounces']


def le3_families(c, show_all):
    out = []
    for n in sorted(c.classes):
        ch = c.chain(n)
        if 'SFXPowerCustomAction' not in ch[1:]:
            continue
        disc = c.prop(n, 'Discipline') or ''
        if not show_all and disc not in ('BIO_CAPMODE_BIOTICS', 'BIO_CAPMODE_TECH'):
            continue
        ranks = c.prop(n, 'Ranks') or ''
        evolved = []
        for m in re.finditer(r'Evolved1Name=\$(\d+)[^}]*?Evolved2Name=\$(\d+)', ranks):
            a, b = (c.text('$' + x) for x in m.groups())
            if a or b:
                evolved.append((a, b))
        entry = {'class': n, 'parent': ch[1] if len(ch) > 1 else '', 'name': c.text(c.prop(n, 'DisplayName')),
                 'discipline': disc.replace('BIO_CAPMODE_', '').lower(), 'powerType': (c.prop(n, 'PowerType') or '').replace('PowerType_', ''),
                 'projectile': short(c.prop(n, 'ProjectileClass')), 'evolutions': evolved,
                 'config': {k: base_value(c.cfg(n, k)) for k in LE3_CONFIG if c.cfg(n, k)},
                 'detonates': bool(c.prop(n, 'ComboDetonators') and c.prop(n, 'ComboDetonators') != '[]'),
                 'effects': {k: short(v) for k in ('CE_CasterCrustTemplate', 'CE_ProjectileTemplate', 'CE_ImpactTemplate',
                                                    'CE_TargetCrustTemplate', 'CE_DeathEffect') if (v := c.prop(n, k))},
                 'package': c.classes[n]['package']}
        out.append(entry)
    return out


# ---- ME1 -------------------------------------------------------------------------------------------------------------
LE1_CODES = {'TK_Throw': 'TKThrow', 'TK_Lift': 'TKLift', 'SD_Warp': 'SDWarp', 'SD_Singularity': 'SDSingularity',
             'KF_Barrier': 'KFBarrier', 'KF_Stasis': 'KFStasis', 'MD_Shock': 'MDShock', 'EL_EMP_Delivery': 'ELEMP',
             'EL_Damping_Delivery': 'ELDamping', 'DC_Sabotage_Delivery': 'DCSabotage', 'DC_Hacking': 'DCHacking',
             'AR_ShieldBoost': 'ARShieldBoost', 'MD_Heal': 'MDHeal'}


def le1_levels(c, label):
    """The talent's own effect levels (Talent_TalentEffectLevels' core rows): GE label -> (level 1, 7, 12)."""
    code = LE1_CODES.get(label)
    t = c.tables.get('Talent_TalentEffectLevels')
    out = {}
    if not code or not t:
        return out
    for row in t['rows']:
        cells = row['cells']
        if cells.get('GameProperty_Label') != f'GP_{code}CoreGFX':
            continue
        ge = (cells.get('GameEffect_Label') or '').replace(f'GE_{code}', '').strip('_')
        vals = [cells.get(f'Level{i}', '') for i in (1, 7, 12)]
        if any(v not in ('', '0', '0.0') for v in vals):
            out.setdefault(ge, vals)
    return out


def le1_families(c, show_all):
    t = c.tables.get('Powers_Powers')
    out = []
    for row in t['rows'] if t else []:
        cells = row['cells']
        disc = cells.get('Discipline', '')
        if not show_all and disc.lower() not in ('biotics', 'tech'):
            continue
        name = ''
        try:
            name = c.strings.get(int(cells.get('DisplayName', '0')), '')
        except ValueError:
            pass
        out.append({'label': cells.get('Label'), 'name': name, 'discipline': disc.lower(), 'type': cells.get('Type'),
                    'effect': cells.get('Effect'), 'aim': (cells.get('AimType') or '').replace('BIO_POWER_AIM_', '').lower(),
                    'shape': cells.get('ImpactShape'), 'location': cells.get('ImpactLocation'), 'script': cells.get('Script'),
                    'params': [cells.get(f'Param{i}') for i in range(1, 6) if cells.get(f'Param{i}')],
                    'vfx': cells.get('VFXAppearance'), 'casterMoves': cells.get('CasterCanMove'),
                    'levels': le1_levels(c, cells.get('Label'))})
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    f = sub.add_parser('families')
    f.add_argument('game', choices=['le1', 'le2', 'le3'])
    f.add_argument('--all', action='store_true', help='combat and unassigned disciplines too')
    f.add_argument('--json')
    s = sub.add_parser('show')
    s.add_argument('game', choices=['le1', 'le2', 'le3'])
    s.add_argument('cls')
    a = ap.parse_args()
    c = Census(a.game)
    if a.cmd == 'show':
        for k in c.chain(a.cls):
            d = c.defaults.get(k)
            print('==', k, '(' + (d['package'] if d else 'no default') + ')')
            for key, v in (d['props'] if d else {}).items():
                print('  ', key, '=', v[:240])
            for name, sec in c.config.items():
                if name.endswith('.' + k.lower()):
                    print('  [config ' + name + ']')
                    for key, v in sec.items():
                        print('    ', key, '=', ';'.join(v)[:240])
        return
    fams = {'le1': le1_families, 'le2': le2_families, 'le3': le3_families}[a.game](c, a.all)
    if a.json:
        with open(a.json, 'w', encoding='utf-8') as out:
            json.dump(fams, out, indent=1)
    for e in fams:
        print(json.dumps(e, ensure_ascii=False)[:1200])


if __name__ == '__main__':
    sys.exit(main())
