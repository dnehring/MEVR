# SPDX-License-Identifier: MIT
"""A save at each of an ME3 mission's own checkpoints, so any part of any mission can be loaded and checked without playing up
to it: ME1's validation saves (tools/conversation-sweep.py saves), for whole missions (research/135).

ME3 marks its checkpoints itself: every autosave is a SFXSeqAct_SaveGame in a level's script, usually inside the shared
REF_Auto_Save sequence with a saved bool. The game sets that bool, saves (a save's `kismet_records` carry it) and clears it; on
a load the sequence finds it still set ("Was this save just loaded?") and fires "Save Loaded", which starts the encounter from
there. So a save written with the mission's map, the checkpoint's place, its plot, its streaming states and its saved bool set
is the save the game would have made there.

  python tools/mission-saves.py scanner                        builds tools/conversation-scan for `scan` (once, and after a change to it)
  python tools/mission-saves.py scan BioP_Cat004 [...]         the mission's script from the installed game (tools/conversation-scan)
  python tools/mission-saves.py list BioP_Cat004 [--json]      its checkpoints, in order, with what is known about each
  python tools/mission-saves.py places [--kind atlas|gun]      where the scanned missions have an Atlas or a mounted gun
  python tools/mission-saves.py jumps BioP_End001              the game's own test jumps (console `ce <name>`; me3-jumps.ps1 plays them)
  python tools/mission-saves.py write BioP_Cat004 [...] --base <save> [--only 3,5] [--place x,y,z,yaw]   new saves and their manifest
  python tools/mission-saves.py write BioP_OmgJck --base <save> --package BioD_OmgJck_600DockBay [--place ...]   a start of our own
  python tools/mission-saves.py dictionary                     every save written, what it is for and how its last load went

What is read off the script, and what is a rule:
- the place: the nearest event before the save that has one (a touch volume's middle) or the teleport that brings the player
  there, moved to the nearest floor node of the mission's navigation graph (scene-reach's nav data) when there is one;
- the plot: every bool the mission's own transitions set is cleared, then the transitions before the checkpoint are played again
  in order (the persistent level's and the squad's own are left alone);
- the streaming states: those switched before the checkpoint, and if the checkpoint's own package still does not show at the
  place, the volume's state that shows it.
Everything a rule chose is in the manifest; a save is only a candidate until tools/le2-halcyon-run/mission-saves.ps1 loaded it.
Reads the owner's saves, never writes over one: outputs go to the scene data folder (le3/missions) and are game data.
"""
from __future__ import annotations

import argparse
import collections
import copy
import datetime
import importlib.util
import json
import math
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCENES = Path(os.environ.get('LOCALAPPDATA', '.')) / 'MEVR' / 'scene-data'
DATA = Path(os.environ.get('MEVR_MISSION_DATA') or SCENES / 'le3' / 'missions')
NAV = Path(os.environ.get('MEVR_MISSION_NAV') or SCENES / 'le3' / 'reach' / 'nav')
SCANNER = SCENES / 'scanner-missions' / 'conversation-scan.exe'  # our own build (`scanner`): the shared one can lack --mission-graph
GAME = Path('C:/Program Files (x86)/Steam/steamapps/common/Mass Effect Legendary Edition/Game/ME3/BioGame')

SAVES = ('SFXSeqAct_SaveGame', 'SFXSeqAct_ForcedSaveGame')
STATES = ('BioSeqAct_SetStreamingState', 'SFXSeqAct_SetStreamingState')
TRANSITION = 'BioSeqAct_PMExecuteTransition'
DEBUG_START, CHAPTER_SAVE, SQUAD_CHOSEN = 17677, 17807, 18821  # the persistent level's own checks at a start (REF_PlaceOnceInPersistent_ME3)
PARTY = {'liara': 17663, 'kaidan': 17664, 'ashley': 17665, 'garrus': 17666, 'edi': 17667, 'prothean': 17668, 'marine': 17692, 'tali': 17836}


class MissionError(ValueError):
    pass


def order_key(package):
    """The mission's own order: BioD_Cat004_125HangarBay is 125; a package without a number comes first."""
    parts = package.split('_')[2:]
    match = re.match(r'\d+', parts[0]) if parts else None
    return (int(match.group()) if match else 0, package.lower())


def plain(state):
    return state in (None, 'None')


class Mission:
    def __init__(self, name, packages, events=None, nodes=None):
        self.name, self.events, self.nodes = name, events or {}, nodes or []
        self.actors = {(p['package'], a['name']): a for p in packages for a in p['actors']}
        self.volumes = [dict(a, package=p['package']) for p in packages for a in p['actors'] if a['class'] == 'BioTriggerStream']
        self.ops = {(p['package'], i): op for p in packages for i, op in enumerate(p['ops'])}
        self.into, self.senders, self.receivers = (collections.defaultdict(list) for _ in range(3))
        for key, op in self.ops.items():
            for _, target, _ in op.get('out', []):
                self.into[(key[0], target)].append(key)
            name = str(self.prop(op, 'EventName') or '').lower()
            if name and op['class'] == 'SeqAct_ActivateRemoteEvent':
                self.senders[name].append(key)
            elif name and op['class'] == 'SeqEvent_RemoteEvent':
                self.receivers[name].append(key)
        self.depths = {}

    @staticmethod
    def prop(op, name, default=None):
        for key, value in (op.get('props') or {}).items():
            if key.lower() == name.lower():
                return value
        return default

    def linked(self, key, label, field, otherwise):
        """An action's value from the variable linked to it, else its own property."""
        for v in (self.ops[key].get('vars') or {}).get(label, []):
            return self.prop(self.ops[(key[0], v)], field)
        return otherwise

    def before(self, key):
        """What can lead to an op: its links, a remote event's senders, and out of a sub-sequence the object it stands in."""
        op = self.ops[key]
        found = list(self.into.get(key, []))
        if op['class'] == 'SeqEvent_RemoteEvent':
            found += self.senders.get(str(self.prop(op, 'EventName') or '').lower(), [])
        if op['class'] == 'SeqEvent_SequenceActivated' and 'parent' in op:
            up = (key[0], op['parent'])
            if not self.into.get(up) and 'parent' in self.ops[up]:
                outer = (key[0], self.ops[up]['parent'])  # SequenceReference_5.REF_Auto_Save: the links are the reference's
                if self.ops[outer]['class'] == 'SequenceReference':
                    up = outer
            found += self.into.get(up, [])
        return found

    def upstream(self, key, depth=60):
        """{op: steps before `key`}, nearest first."""
        seen, queue = {key: 0}, collections.deque([key])
        while queue:
            at = queue.popleft()
            if seen[at] >= depth:
                continue
            for source in self.before(at):
                if source not in seen:
                    seen[source] = seen[at] + 1
                    queue.append(source)
        return seen

    # ---- checkpoints -------------------------------------------------------------------------------------------------------
    def checkpoints(self):
        found = [self.checkpoint(key) for key, op in self.ops.items() if op['class'] in SAVES and self.own(key[0])]
        found.sort(key=lambda c: (order_key(c['package']), len(c['chain']), c['path']))
        for number, checkpoint in enumerate(found, 1):
            checkpoint['number'] = number
        return found

    def spot(self, package):
        """A start of our own where the game has no checkpoint: a part of the mission as the player first enters it, everything
        before it done and nothing in it."""
        name = next((p for p in {k[0] for k in self.ops} if p.lower() == package.lower()), None)
        if not name:
            raise MissionError(f'{package} is no part of {self.name}')
        return dict(number=1000 + order_key(name)[0], package=name, path='', op=None, owner=None, guid=None, chain={}, label=f'start of {name.split("_")[-1]}',
                    place=None, checks=[], after=set())

    def checkpoint(self, key):
        owner, guid = key, None
        at = key
        while 'parent' in self.ops[at]:
            at = (key[0], self.ops[at]['parent'])
            if self.ops[at]['class'] == 'SequenceReference':
                owner = at
                break
        for variables in (self.ops[owner].get('vars') or {}).values():
            for v in variables:
                if self.ops[(key[0], v)]['class'] == 'SFXSeqVar_SavedBool':
                    guid = self.ops[(key[0], v)].get('guid')
        chain = self.upstream(key)
        checks = [dict(plot=self.prop(self.ops[k], 'm_nIndex'), why=self.prop(self.ops[k], 'm_aObjComment'), steps=n)
                  for k, n in chain.items() if self.ops[k]['class'] == 'BioSeqAct_PMCheckState' and n <= 12]
        return dict(package=key[0], path=self.ops[key]['path'], op=key, owner=owner, guid=guid, chain=chain, label=self.label(owner),
                    place=self.place(chain), checks=checks)

    def label(self, key):
        """A checkpoint's name: what the designers wrote on it or on the sequences it stands in."""
        names, at = [], key
        while True:
            op = self.ops[at]
            comment = self.prop(op, 'm_aObjComment')
            comment = ' '.join(comment) if isinstance(comment, list) else comment
            if comment and len(comment) < 70:
                names.append(comment.strip())
            leaf = op['path'].split('.')[-1]
            if op['class'] == 'Sequence' and leaf not in ('Main_Sequence', 'REF_Auto_Save') and not re.match(r'(Sequence|Prefab)', leaf):
                names.append(leaf)
            if 'parent' not in op:
                break
            at = (key[0], op['parent'])
        return ' / '.join(dict.fromkeys(names)) or key[0].split('_')[-1]

    def place(self, chain):
        """The nearest place on the way to a save: where a teleport puts the player, or the volume he walked into."""
        for at, steps in chain.items():
            op = self.ops[at]
            variables = op.get('vars') or {}
            if op['class'] == 'SeqAct_Teleport' and any(self.ops[(at[0], v)]['class'] == 'SeqVar_Player' for v in variables.get('Target', [])):
                for v in variables.get('Destination', []):
                    held = str(self.prop(self.ops[(at[0], v)], 'ObjValue') or '').split('.')[-1]
                    actor = self.actors.get((at[0], held))
                    if actor and 'at' in actor:
                        return dict(at=actor['at'], yaw=actor.get('yaw', 0.0), how=f'teleport {held}', steps=steps)
            if op.get('origin') and 'Touch' in op['class']:
                actor = self.actors.get((at[0], op['origin'])) or {}
                if 'box' in actor:
                    lo, hi = actor['box']
                    return dict(at=[(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, min((lo[2] + hi[2]) / 2, lo[2] + 100)], yaw=None,
                                how=f'touch {op["origin"]}', steps=steps)
                if 'at' in actor:
                    return dict(at=actor['at'], yaw=None, how=f'touch {op["origin"]}', steps=steps)
        return None

    # ---- the floor ---------------------------------------------------------------------------------------------------------
    def floor(self, at, package=None):
        """The nearest floor node, on the place's own floor first; without a place, the middle of the package's own nodes."""
        if at is None:
            own = [n for n in self.nodes if n['package'] == package]
            if not own:
                return None
            middle = [sorted(n['at'][k] for n in own)[len(own) // 2] for k in range(3)]
            return min(own, key=lambda n: math.dist(n['at'], middle))
        return min(self.nodes, key=lambda n: math.dist(n['at'][:2], at[:2]) + 3 * abs(n['at'][2] - at[2]), default=None)

    def facing(self, at, package):
        """Without an authored facing: toward the middle of the package's floor."""
        own = [n['at'] for n in self.nodes if n['package'] == package]
        if not own:
            return 0.0
        return math.degrees(math.atan2(sum(n[1] for n in own) / len(own) - at[1], sum(n[0] for n in own) / len(own) - at[0])) % 360

    # ---- plot and streaming ------------------------------------------------------------------------------------------------
    def bools_of(self, event_id):
        """The (bool, value) pairs a transition sets; a substate that turns on turns its parent on."""
        pairs = []
        for element in self.events.get(event_id, []):
            data = element['data']
            if element['type'] in ('BioStateEventElementBool', 'BioStateEventElementSubstate'):
                pairs.append((data['GlobalBool'], bool(data['NewState'])))
                if data.get('ParentIndex', -1) >= 0 and data.get('ParentTypeOr') and data['NewState']:
                    pairs.append((data['ParentIndex'], True))
        return pairs

    def own(self, package):
        """Whether a package is the mission's own part: BioD_Cat004_125HangarBay is BioP_Cat004's; the persistent level's
        start, the squad's (BioH_*) and what other levels lend are not."""
        return package.lower() != self.name.lower() and package.lower().split('_')[1:2] == self.name.lower().split('_')[1:2]

    def depth(self, key):
        """How far into its script an op stands: how many ops can lead to it."""
        if key not in self.depths:
            self.depths[key] = len(self.upstream(key, 30))
        return self.depths[key]

    def following(self, checkpoint):
        """The ops that follow the checkpoint, remote events included: what has not happened yet."""
        if 'after' not in checkpoint:
            seen, queue = {checkpoint['owner'], checkpoint['op']}, collections.deque([checkpoint['owner'], checkpoint['op']])
            while queue:
                at = queue.popleft()
                op = self.ops[at]
                nexts = [(at[0], target) for _, target, _ in op.get('out', [])]
                if op['class'] == 'SeqAct_ActivateRemoteEvent':
                    nexts += self.receivers.get(str(self.prop(op, 'EventName') or '').lower(), [])
                for n in nexts:
                    if n not in seen:
                        seen.add(n)
                        queue.append(n)
            checkpoint['after'] = seen
        return checkpoint['after']

    def history(self, checkpoint):
        """{op: steps} of everything known to have run in the checkpoint's own part: its chain, and the chains of the
        transitions that set what the plot checks on it wait for."""
        if 'history' in checkpoint:
            return checkpoint['history']
        chain = dict(checkpoint['chain'])
        here = order_key(checkpoint['package'])
        waits = {c['plot'] for c in checkpoint['checks']}
        for key, op in self.ops.items():
            if op['class'] == TRANSITION and self.own(key[0]) and order_key(key[0]) <= here and key not in chain \
                    and any(value and flag in waits for flag, value in self.bools_of(self.prop(op, 'm_nIndex'))) \
                    and key not in self.following(checkpoint):
                for source, steps in self.upstream(key, 30).items():
                    chain.setdefault(source, 1000 + steps)
        checkpoint['history'] = chain
        return chain

    def ran(self, checkpoint, classes):
        """The ops of `classes` that ran before a checkpoint, in order: the earlier packages' by the mission's own numbers, then
        the checkpoint's own history, the furthest first."""
        chain, here = self.history(checkpoint), order_key(checkpoint['package'])[0]
        earlier, own = [], []
        for key, op in self.ops.items():
            if op['class'] in classes and self.own(key[0]):
                if 0 < order_key(key[0])[0] < here:
                    earlier.append(key)
                elif key in chain:
                    own.append(key)
        return sorted(earlier, key=lambda k: (order_key(k[0]), self.depth(k), k)) + sorted(own, key=lambda k: (-chain[k], k))

    def plot(self, checkpoint):
        """({bool: value}, transitions applied): the mission's own bools as they stand at the checkpoint."""
        flags = {flag: False for key, op in self.ops.items() if op['class'] == TRANSITION and self.own(key[0])
                 for flag, _ in self.bools_of(self.prop(op, 'm_nIndex'))}
        applied = [self.prop(self.ops[key], 'm_nIndex') for key in self.ran(checkpoint, (TRANSITION,))]
        for number in applied:
            flags.update(self.bools_of(number))
        return flags, applied

    def switch(self, key):
        """(streaming state, on) of an op that switches one."""
        return (self.linked(key, 'State Name', 'NameValue', self.prop(self.ops[key], 'StateName')),
                bool(self.linked(key, 'New Value', 'bValue', self.prop(self.ops[key], 'NewValue', False))))

    def states(self, checkpoint):
        """{streaming state: on} at the checkpoint, every state the mission's volumes know listed."""
        known = {s['state']: False for v in self.volumes for s in v['states'] if not plain(s['state'])}
        for key in self.ran(checkpoint, STATES):
            name, on = self.switch(key)
            if not plain(name):
                known[name] = on
        return known

    def left(self, checkpoint):
        """Whether the checkpoint's part switched itself off before its save: its own script turned a state that shows it off."""
        package = checkpoint['package']
        showing = {s['state'] for v in self.volumes for s in v['states'] if package.lower() in (n.lower() for n in s['visible'])}
        return any(key[0] == package and not on and name in showing
                   for key in self.ran(checkpoint, STATES) for name, on in [self.switch(key)])

    @staticmethod
    def inside(volume, at, margin=60):
        box = volume.get('box')
        return bool(box) and all(box[0][k] - margin <= at[k] <= box[1][k] + margin for k in range(3))

    def shown(self, at, states):
        """(visible, loaded) levels round a place: each streaming volume's last active state, its plain one without any."""
        visible, loaded = {}, {}
        for volume in self.volumes:
            if self.inside(volume, at):
                active = [s for s in volume['states'] if plain(s['state']) or states.get(s['state'])]
                if active:
                    visible.update(dict.fromkeys(active[-1]['visible']))
                    loaded.update(dict.fromkeys(active[-1]['load']))
        return list(visible), list(loaded)

    def shows(self, package, at, states):
        return package.lower() in (v.lower() for v in self.shown(at, states)[0])

    def show(self, package, at, states):
        """Turn on the state that shows a package at a place when the states so far do not; its name, or None."""
        if self.shows(package, at, states):
            return None
        for volume in self.volumes:
            if not self.inside(volume, at):
                continue
            for number, state in enumerate(volume['states']):
                if not plain(state['state']) and package.lower() in (v.lower() for v in state['visible']):
                    trial = dict(states, **{state['state']: True})
                    trial.update({later['state']: False for later in volume['states'][number + 1:] if not plain(later['state'])})
                    if self.shows(package, at, trial):
                        states.update(trial)
                        return state['state']
        return None

    def candidate(self, checkpoint, place=None):
        """Everything a save at this checkpoint needs, and what is doubtful about it; None without any place."""
        doubts, package, where = [], checkpoint['package'], checkpoint['place']
        node = self.floor(where['at'] if where else None, package)
        yaw = where and where['yaw']
        if place:
            at, how = list(place[:3]), 'given'
            yaw = place[3] if len(place) > 3 else None
        elif where and node and math.dist(node['at'][:2], where['at'][:2]) < 1500:
            at, how = list(node['at']), where['how'] + ', to the floor node'
        elif where:
            at, how = list(where['at']), where['how']
            doubts.append('no floor node near the place')
        elif node:
            at, how = list(node['at']), 'the middle of its package'
            doubts.append('no event with a place leads to it')
        else:
            return None
        if yaw is None:
            yaw = self.facing(at, package)
        states = self.states(checkpoint)
        # A part that switched itself off before its save (Jacob's landing fight: state_AssaultDone, then the save) stays off.
        handed = not self.shows(package, at, states) and self.left(checkpoint)
        opened = None if handed else self.show(package, at, states)
        if opened:
            doubts.append(f'{opened} turned on to show its package')
        if not handed and not self.shows(package, at, states):
            doubts.append('its package does not show there')
        if checkpoint['op'] and not checkpoint['guid']:
            doubts.append('no saved bool: only its plot says where it is')
        visible, loaded = self.shown(at, states)
        flags, applied = self.plot(checkpoint)
        return dict(at=at, yaw=yaw, how=how, states=states, visible=visible, loaded=loaded, flags=flags, transitions=applied, doubts=doubts,
                    handed=handed)

    def special(self):
        """The placed mounted guns, and where the script brings in the player's Atlas."""
        rows = [dict(kind='gun', package=package, name=name, at=actor.get('at'), yaw=actor.get('yaw'))
                for (package, name), actor in self.actors.items() if 'MountedGun' in actor['class']]
        for key, op in self.ops.items():
            if any('atlasunmanned' in name.lower() for name in op.get('makes', [])):
                spots = [str(self.prop(self.ops[(key[0], v)], 'ObjValue') or '').split('.')[-1] for v in (op.get('vars') or {}).get('Spawn Points', [])]
                spot = next((self.actors[(key[0], s)] for s in spots if (key[0], s) in self.actors), {})
                rows.append(dict(kind='atlas', package=key[0], name=op['path'].split('Main_Sequence.')[-1], at=spot.get('at'), yaw=spot.get('yaw')))
        return rows

    def jumps(self):
        """The named console events of the mission's scripts: the developers' own jumps and switches."""
        return [dict(name=self.prop(op, 'ConsoleEventName'), package=key[0], what=self.prop(op, 'EventDesc') or '')
                for key, op in self.ops.items() if op['class'] == 'SeqEvent_Console' and self.prop(op, 'ConsoleEventName')]


# ---- files ------------------------------------------------------------------------------------------------------------------
def lines(path):
    with open(path, encoding='utf-8-sig') as file:
        return [json.loads(line) for line in file if line.strip()]


def load_mission(name, folder=None, nav=None):
    folder, nav = Path(folder or DATA), Path(nav or NAV)
    path = folder / f'{name.lower()}.jsonl'
    if not path.exists():
        raise MissionError(f'{name} has not been scanned: python tools/mission-saves.py scan {name}')
    rows = lines(path)
    events = {row['id']: row['elements'] for row in lines(folder / 'plot-events.jsonl')} if (folder / 'plot-events.jsonl').exists() else {}
    graph = nav / f'le3-{name.lower()}.jsonl'
    nodes = [row for row in lines(graph) if row['kind'] == 'node'] if graph.exists() else []
    persistent = next((r['persistent'] for r in rows if r['kind'] == 'summary'), name)
    return Mission(persistent, [r for r in rows if r['kind'] == 'package'], events, nodes)


def codec():
    spec = importlib.util.spec_from_file_location('mevr_le3_save', HERE / 'le3-save.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


# ---- the save ---------------------------------------------------------------------------------------------------------------
def fight(player):
    """The player as a mission has them: the class's combat pawn, the loadout's weapons carried (a hub save lists none)."""
    player['class_name'] = re.sub(r'NonCombat$', '', player['class_name'])
    player['is_combat_pawn'], player['is_injured_pawn'] = True, False
    if not player['weapons']:
        carried = [v for v in player['weapons_loadout'].values() if v and v != 'None']
        for number, weapon in enumerate(carried):
            player['weapons'].append(dict(class_name=weapon.split('.')[-1], ammo_used_count=0, ammo_total=200, current_weapon=number == 0,
                                          was_last_weapon=number == 0, ammo_power_name='None', ammo_power_source_tag='None'))


def compose(base, mission, checkpoint, candidate, squad=()):
    """The base save's decoded data moved to the checkpoint."""
    data = copy.deepcopy(base)
    data['base_level_name'] = mission.name
    data['location'] = dict(zip('xyz', (float(v) for v in candidate['at'])))
    data['rotation'] = dict(pitch=0, yaw=int(round(candidate['yaw'] / 360 * 65536)) & 0xFFFF, roll=0)
    data['end_game_state'] = 0
    shown = {n: True for n in candidate['visible']}
    shown.update({n: False for n in candidate['loaded'] if n not in shown})
    data['levels'] = [dict(name=n, should_be_loaded=True, should_be_visible=on) for n, on in shown.items()]
    data['streaming_states'] = [dict(name=n, is_active=on) for n, on in candidate['states'].items()]
    data['kismet_records'] = [dict(guid=checkpoint['guid'], value=True)] if checkpoint['guid'] else []
    for name in ('doors', 'placeables', 'pawns', 'objective_markers'):
        data[name] = []
    flags = dict(candidate['flags'])
    flags.update({DEBUG_START: True, CHAPTER_SAVE: False, SQUAD_CHOSEN: False})
    flags.update({number: name in squad for name, number in PARTY.items()})
    bits = data['plot']['booleans']
    bits.extend([False] * (max(flags) + 1 - len(bits)))
    bits.extend([False] * (-len(bits) % 32))
    for number, value in flags.items():
        bits[number] = value
    fight(data['player'])
    return data


def encode(le3, base, data):
    """The bytes of a whole save (the base keeps its strings' forms), read back and encoded again before anyone sees them."""
    payload = base.encode(le3.SCHEMA, data)
    raw = payload + struct.pack('<I', le3.reader.crc32_bzip2(payload))
    le3.Save(raw).roundtrip()
    return raw


def slug(text):
    return re.sub(r'[^a-z0-9]+', '-', text.lower()).strip('-')[:48]


def write(args):
    le3 = codec()
    base = le3.Save.load(args.base)
    base.roundtrip()
    if len(args.maps) > 1 and (args.only or args.package or args.place):
        raise MissionError('--only, --package and --place go with one mission')
    for name in args.maps:
        write_mission(le3, base, name, args)
    return 0


def write_mission(le3, base, name, args):
    mission = load_mission(name)
    folder = DATA / 'saves' / name.lower()
    folder.mkdir(parents=True, exist_ok=True)
    manifest = folder / 'manifest.json'
    known = json.loads(manifest.read_text(encoding='utf-8')) if manifest.exists() else dict(map=mission.name, saves=[])
    only = {int(n) for n in args.only.split(',')} if args.only else None
    place = [float(v) for v in args.place.split(',')] if args.place else None
    squad = tuple(n for n in args.squad.split(',') if n)
    if place and (len(place) not in (3, 4) or not (args.package or only and len(only) == 1)):
        raise MissionError('--place x,y,z[,yaw] goes with --only <one checkpoint> or --package')
    if len(squad) > 2 or any(n not in PARTY for n in squad):
        raise MissionError('--squad takes up to two of ' + ', '.join(PARTY))
    for checkpoint in [mission.spot(args.package)] if args.package else mission.checkpoints():
        if only and checkpoint['number'] not in only:
            continue
        candidate = mission.candidate(checkpoint, place)
        if not candidate:
            print(f'{checkpoint["number"]:3} {checkpoint["label"]}: no place known, not written')
            continue
        raw = encode(le3, base, compose(base.data, mission, checkpoint, candidate, squad))
        sha = le3.reader.sha256(raw)
        file = folder / f'{checkpoint["number"]:02}-{slug(checkpoint["label"])}-{sha[:8]}.pcsav'
        if not file.exists():
            with open(file, 'xb') as out:
                out.write(raw)
        row = dict(number=checkpoint['number'], label=checkpoint['label'], package=checkpoint['package'], path=checkpoint['path'],
                   guid=checkpoint['guid'], file=file.name, sha256=sha, at=[round(v, 1) for v in candidate['at']], yaw=round(candidate['yaw'], 1),
                   how=candidate['how'], doubts=candidate['doubts'], states=[n for n, on in candidate['states'].items() if on],
                   visible=candidate['visible'], transitions=candidate['transitions'], handed=candidate['handed'],
                   written=datetime.datetime.now().isoformat(timespec='seconds'))
        known['saves'] = sorted([r for r in known['saves'] if r['number'] != row['number']] + [row], key=lambda r: r['number'])
        show_row(row)
    manifest.write_text(json.dumps(known, indent=1), encoding='utf-8')


def show_row(row):
    print(f'{row["number"]:3} {row["label"][:46]:46} {row["package"]:30} {str(row["at"] and [round(v) for v in row["at"]]):24} '
          f'{(row["how"] or "")[:40]:40} {"; ".join(row["doubts"])}')


def scanned(path, mode):
    """What is wrong with a fresh scan, or None: a scanner without the mode still exits 0, with a plain scan's empty file."""
    lines = path.read_text(encoding='utf-8').splitlines() if path.exists() else []
    if mode[0] == '--plot-events':
        return None if len(lines) > 1 else 'no plot transitions'
    last = json.loads(lines[-1]) if lines else {}
    return None if last.get('kind') == 'summary' and last.get('packages') else 'no packages of the mission'


def build_scanner(args):
    if not args.lex_dir.is_dir():
        raise MissionError(f'no Legendary Explorer at {args.lex_dir}: --lex-dir <its folder>')
    return subprocess.run(['dotnet', 'build', str(HERE / 'conversation-scan' / 'ConversationScan.csproj'), '-c', 'Release', '-v', 'q', '-o',
                           str(SCANNER.parent), f'-p:LexDir={args.lex_dir}']).returncode


def scan(args):
    if not Path(args.scanner).exists():
        raise MissionError(f'no scanner at {args.scanner}: python tools/mission-saves.py scanner')
    DATA.mkdir(parents=True, exist_ok=True)
    jobs = [(f'{m.lower()}.jsonl', ['--mission-graph', m]) for m in args.maps]
    if not (DATA / 'plot-events.jsonl').exists():
        jobs.insert(0, ('plot-events.jsonl', ['--plot-events']))
    failed = 0
    for name, mode in jobs:
        fresh = DATA / (name + '.new')
        fresh.unlink(missing_ok=True)
        done = subprocess.run([str(args.scanner), str(args.game), str(fresh), *mode, '--game', 'LE3', '--threads', str(args.threads)])
        wrong = f'exit {done.returncode}' if done.returncode else scanned(fresh, mode)
        if wrong:  # the scan that is there stays
            failed += 1
            print(f'{name}: {wrong}, not replaced (is {args.scanner} older than the source? python tools/mission-saves.py scanner)', file=sys.stderr)
        else:
            os.replace(fresh, DATA / name)
    return int(failed > 0)


def listing(args):
    mission = load_mission(args.map)
    rows = []
    for checkpoint in mission.checkpoints():
        candidate = mission.candidate(checkpoint) or dict(at=None, how=None, doubts=['no place'], states={})
        rows.append(dict(number=checkpoint['number'], label=checkpoint['label'], package=checkpoint['package'], guid=checkpoint['guid'],
                         at=candidate['at'], how=candidate['how'], doubts=candidate['doubts'], checks=checkpoint['checks'][:4],
                         states=[n for n, on in candidate['states'].items() if on]))
    if args.json:
        print(json.dumps(rows, indent=1))
        return 0
    for row in rows:
        show_row(row)
    print(f'{len(rows)} checkpoints, {sum(not r["doubts"] for r in rows)} without a doubt')
    return 0


def places(args):
    for path in sorted(DATA.glob('bio*.jsonl')):
        mission = load_mission(path.stem)
        for row in mission.special():
            if args.kind in (None, row['kind']):
                print(f'{row["kind"]:5} {mission.name:14} {row["package"]:30} {row["name"][:64]:64} {row["at"] and [round(v) for v in row["at"]]}')
    return 0


def jumps(args):
    for row in load_mission(args.map).jumps():
        print(f'{row["name"]:26} {row["package"]:30} {row["what"]}'.rstrip())
    return 0


def judge_load(row, evidence, reach=1500):
    """(verdict, why) of one load from the runner's evidence: the console's own answers after the world stood a few seconds."""
    if evidence.get('loadError'):
        return 'no load', evidence['loadError']
    state = re.search(r'world World (\S+?)\.\S+; pawn (\S+) .*? at \((-?\d+), (-?\d+), (-?\d+)\); game mode (-?\d+)', evidence.get('state') or '')
    if not state:
        return 'no answer', (evidence.get('state') or 'nothing')[:160]
    world, pawn, mode = state.group(1), state.group(2), int(state.group(6))
    if world.lower() != evidence['map'].lower():
        return 'wrong world', world
    at = [int(state.group(n)) for n in (3, 4, 5)]
    away = math.dist(at, row['at'])
    wrong = []
    if 'NonCombat' in pawn:
        wrong.append(f"not a mission's pawn ({pawn})")
    if away > reach:
        wrong.append(f'{away / 100:.0f} m from its place, at {at}')
    shown = re.search(rf'(?mi)^\s*{re.escape(row["package"])} loaded=(\d) visible=(\d)', evidence.get('chunks') or '')
    if row.get('handed'):  # its own script had switched it off: what it handed on to has to stand there
        missing = [n for n in row['visible'] if not re.search(rf'(?mi)^\s*{re.escape(n)} loaded=1 visible=1', evidence.get('chunks') or '')]
        if missing or not row['visible']:
            wrong.append('what follows its package not shown: ' + ', '.join(missing or ['nothing known']))
    elif shown and shown.groups() != ('1', '1'):
        wrong.append(f'{row["package"]} not shown')
    note = f'game mode {mode}, {pawn}, {away / 100:.0f} m from its place'
    return ('off', '; '.join(wrong) + f' ({note})') if wrong else ('ok', note)


def judge(args):
    evidence = json.loads(Path(args.evidence).read_text(encoding='utf-8-sig'))
    folder = DATA / 'saves' / evidence['map'].lower()
    rows = json.loads((folder / 'manifest.json').read_text(encoding='utf-8'))['saves']
    row = next((r for r in rows if r['sha256'] == evidence['sha256']), None)
    if not row:
        raise MissionError(f'no save {evidence["sha256"][:8]} in {folder}')
    verdict, why = judge_load(row, evidence)
    with open(folder / 'results.jsonl', 'a', encoding='utf-8') as out:
        out.write(json.dumps(dict(sha256=row['sha256'], number=row['number'], at=evidence['at'], verdict=verdict, why=why,
                                  seconds=evidence.get('seconds'), snapshot=evidence.get('snapshot'))) + '\n')
    print(f'{row["number"]:4} {row["label"][:50]:50} {verdict}: {why}')
    return 0 if verdict == 'ok' else 1


def dictionary(args):
    for path in sorted((DATA / 'saves').glob('*/manifest.json')):
        known = json.loads(path.read_text(encoding='utf-8'))
        done = path.parent / 'results.jsonl'
        results = {row['sha256']: row for row in lines(done)} if done.exists() else {}
        print(f'{known["map"]}: {len(known["saves"])} saves in {path.parent}')
        for row in known['saves']:
            last = results.get(row['sha256'])
            verdict = f'{last["verdict"]} {last.get("why") or ""}' if last else 'not loaded yet'
            print(f'  {row["number"]:3} {row["label"][:50]:50} {row["package"]:30} {verdict}')
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('scanner')
    one.add_argument('--lex-dir', type=Path, default=Path(os.environ.get('MEVR_LEX_DIR') or HERE.parent / 'mod-manager' / 'ME3TweaksModManager' / 'data'
                                                          / 'ExternalTools' / 'Legendary Explorer (Nightly)'))
    one.set_defaults(run=build_scanner)
    one = commands.add_parser('scan')
    one.add_argument('maps', nargs='+')
    one.add_argument('--game', default=GAME)
    one.add_argument('--scanner', default=SCANNER)
    one.add_argument('--threads', type=int, default=4)
    one.set_defaults(run=scan)
    one = commands.add_parser('list')
    one.add_argument('map')
    one.add_argument('--json', action='store_true')
    one.set_defaults(run=listing)
    one = commands.add_parser('places')
    one.add_argument('--kind', choices=('atlas', 'gun'))
    one.set_defaults(run=places)
    one = commands.add_parser('jumps')
    one.add_argument('map')
    one.set_defaults(run=jumps)
    one = commands.add_parser('write')
    one.add_argument('maps', nargs='+')
    one.add_argument('--base', required=True, help='a save of the career to start from; only read')
    one.add_argument('--only', help='checkpoint numbers, comma separated')
    one.add_argument('--package', help='a save of our own at the start of this part of the mission instead of a checkpoint')
    one.add_argument('--place', help='x,y,z[,yaw] for one checkpoint whose rule chose badly')
    one.add_argument('--squad', default='liara,garrus', help='up to two of: ' + ', '.join(PARTY) + '; empty for none')
    one.set_defaults(run=write)
    one = commands.add_parser('judge', help="the runner's: one load's evidence into a verdict")
    one.add_argument('evidence')
    one.set_defaults(run=judge)
    commands.add_parser('dictionary').set_defaults(run=dictionary)
    args = parser.parse_args(argv)
    try:
        return args.run(args)
    except (MissionError, OSError) as error:
        print(f'mission-saves: {error}', file=sys.stderr)
        return 2


if __name__ == '__main__':
    raise SystemExit(main())
