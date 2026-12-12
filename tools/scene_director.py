# SPDX-License-Identifier: MIT
"""Join a private pose census to a recorded conversation. Nothing here controls the game."""
from collections import defaultdict
import json
import math
import re


def records(path, kinds):
    with path.open(encoding='utf-8-sig') as src:
        for line in src:
            # Animation records may start with long bone arrays before the kind field.
            if any('"' + k + '"' in line for k in kinds):
                item = json.loads(line)
                if item.get('kind') in kinds:
                    yield item


def stage_for(name, scans, game=None):
    """An unresolved or ambiguous stage has no usable coordinates."""
    candidates = {}
    for path in scans:
        for src in sorted(path.glob('*.jsonl')) if path.is_dir() else [path]:
            for r in records(src, ['start']):
                if game is not None and r.get('game', game) != game:
                    continue
                if (r.get('conv') or '').casefold() != name or not r.get('stageNodes'):
                    continue
                nodes = {n['name'].casefold(): n for n in r['stageNodes']}
                candidates[json.dumps(nodes, sort_keys=True)] = nodes
    return next(iter(candidates.values())) if len(candidates) == 1 else {}


def camera(cam, stage):
    """Keep planar bearing and candidate stage node separate from actual gaze."""
    v = stage.get((cam.get('cam') or '').casefold())
    event = dict(t=cam.get('t'), camera=cam.get('cam'), standard=cam.get('standard'))
    if not v or v.get('yaw') is None or not v.get('at'):
        return event
    event.update(at=v['at'], yaw=v['yaw'])
    candidates = []
    for name, node in stage.items():
        if not re.fullmatch(r'node\d+', name) or not node.get('at'):
            continue
        x, y = [node['at'][i] - v['at'][i] for i in (0, 1)]
        if math.hypot(x, y) < 1:
            continue
        angle = abs((math.degrees(math.atan2(y, x)) - v['yaw'] + 180) % 360 - 180)
        candidates.append((round(angle, 2), name))
    event['nearestAxis'] = sorted(candidates)[:2]
    return event


def describe(line, stage, clips=None):
    cameras = [camera(c, stage) for c in line.get('cameras', []) if not c.get('disabled')]
    cuts = sorted(set(line.get('cuts') or []))
    gestures, placements, poses = [], [], []
    for track in line.get('gestures', []):
        if track.get('disabled'):
            continue
        if track.get('startPose'):
            poses.append(dict(actor=track.get('actor'), pose=track['startPose']))
        for k in track.get('keys', []):
            if k.get('invalid') or k.get('weight', 1) <= 0:
                continue
            if any(k.get(a) for a in ('pose', 'gesture', 'trans')):
                event = dict(actor=track.get('actor'), **{a: k.get(a) for a in
                             ('t', 'pose', 'gesture', 'trans', 'snap', 'rate')})
                travel = {}
                for kind in ('pose', 'gesture', 'trans'):
                    if k.get(kind) and k.get(kind+'Set'):
                        key = (k[kind+'Set'].casefold(), k[kind].casefold())
                        if clips and clips.get(key) is not None:
                            travel[kind] = clips[key]
                event['clipExcursionCm'] = travel
                gestures.append(event)
    for track in line.get('facings', []):
        if not track.get('disabled'):
            for k in track.get('keys', []):
                placements.append(dict(actor=track.get('actor'), t=k.get('t'), node=k.get('node'),
                                       yaw=k.get('ori') if k.get('apply') else None))
    # Separate the first setup at t=0 from subsequent changes. A shot cut alone
    # cannot establish a reveal, a relocation or an instruction to turn.
    tags = action_tags(placements, gestures)
    if any(t > 0 for t in cuts) or any((c['t'] or 0) > 0 for c in cameras):
        tags.insert(0, 'shot_change')
    boundaries = sorted(set(cuts + [c['t'] for c in cameras if c['t'] is not None] + [0]))
    shots = []
    for start in boundaries:
        if start < 0 or (line.get('length') and start >= line['length']):
            continue
        selected = [i for i, c in enumerate(cameras) if c['t'] == start]
        shots.append(dict(start=start, cameraIndex=selected[0] if len(selected) == 1 else None))
    return dict(length=line.get('length'), cameras=cameras, cuts=cuts, gestures=gestures,
                placements=placements, poses=poses, cues=tags, shots=shots)


def action_tags(placements, gestures):
    tags = []
    if any(p['yaw'] is not None for p in placements):
        tags.append('authored_facing')
    if any((p['t'] or 0) > 0 and p['node'] for p in placements):
        tags.append('placement_key')
    if any(k['gesture'] or k['trans'] for k in gestures):
        tags.append('performance')
    if any(k['snap'] for k in gestures):
        tags.append('pose_snap')
    travelers = {k['actor'].casefold() for k in gestures if k['actor']
                 and max(k['clipExcursionCm'].values(), default=0) >= 30}
    if travelers:
        tags.append('clip_travel')
    if any((p['t'] or 0) > 0 and p['node'] and (p['actor'] or '').casefold() in travelers for p in placements):
        tags.append('travel_with_placement')
    if any((k.get('gesture') or '').casefold().startswith('2p_') for k in gestures):
        tags.append('paired_animation')
    return tags


def speaker_window(line, frames):
    """Latest possible cue time from a bracketed entry change. No inferred clip end."""
    latest = frames[-1].get('lineUpperS')
    names = [(n or '').casefold() for n in line.get('speakers', [])]
    speaker = line.get('speaker')
    owners = {f.get('owner') for f in frames}
    counts = defaultdict(int)

    def relevant(event):
        t = event['t']
        if latest is not None and t is not None and t > latest:
            counts['future'] += 1
            return False
        actor = (event['actor'] or '').casefold()
        # Paired actions can constrain both actors even on the partner's track.
        if (event.get('gesture') or '').casefold().startswith('2p_'):
            return True
        if actor == 'speaker':
            return True
        if actor == 'player':
            other = True
        elif actor == 'owner' and owners == {False} and speaker is not None and speaker >= 0:
            other = True
        elif actor == 'owner' and owners == {True}:
            return True
        elif (actor and names.count(actor) == 1 and speaker is not None
              and 0 <= speaker < len(names) and names[speaker]):
            other = actor != names[speaker]
        else:
            counts['unresolved'] += 1
            return True
        if other:
            counts['otherActor'] += 1
        return not other

    placements = [e for e in line['placements'] if relevant(e)]
    gestures = [e for e in line['gestures'] if relevant(e)]
    return dict(cues=action_tags(placements, gestures), latestS=latest, events=dict(counts))


def index_clip(clips, r):
    p = r.get('pelvis') or []
    if len(p) >= 6 and len(p) % 3 == 0:
        key = (r['set'].casefold(), r['seq'].casefold())
        value = round(max(math.dist(p[:2], p[i:i+2]) for i in range(0, len(p), 3)), 2)
        clips[key] = value if clips.get(key, value) == value else None


def authored(conversation, poses, scans):
    name = conversation.removeprefix('BioConversation ').casefold()
    convs, lines, clips = [], defaultdict(list), {}
    for path in poses:
        for r in records(path, ['conversation', 'line', 'anim']):
            if r['kind'] == 'anim':
                index_clip(clips, r)
            elif r['kind'] == 'conversation' and r['name'].casefold() == name:
                convs.append(r)
            elif r['kind'] == 'line' and r['conversation'].casefold() == name:
                lines[r['node']].append(r)
    if len(convs) != 1:
        return {}
    return bind_entries(convs[0], lines, stage_for(name, scans), clips)


def bind_entries(conv, lines, stage, clips):
    result = {}
    replies = conv.get('replies', [])
    for index, entry in enumerate(conv['entries']):
        node = entry.get('exportId')
        if node and len(lines[node]) == 1:
            options = []
            for ri in entry.get('replies', []):
                if 0 <= ri < len(replies):
                    reply = replies[ri]
                    rid = reply.get('exportId')
                    options.append(dict(index=ri, export=rid, next=reply.get('entries', []),
                                        track=describe(lines[rid][0], stage, clips)
                                        if rid and len(lines[rid]) == 1 else None))
            result[index] = dict(export=node, speaker=entry.get('speaker'), listener=entry.get('listener'),
                                 speakers=conv.get('speakers') or [],
                                 replies=options, **describe(lines[node][0], stage, clips))
    return result


def classify(beat, entry, authored_lines, next_entry=None):
    """Authored events live on the line clock. Recorded samples use elapsed play time."""
    result = dict(entry=entry, interaction='unknown', match='unresolved', cues=[])
    if beat['actor'] <= 0 or beat['peer'] < 0 or beat['actor'] == beat['peer']:
        return result
    result['interaction'] = 'third_party' if beat['peer'] else 'player_exchange'
    line = authored_lines.get(entry)
    if beat['role'] == 'listener':
        options = [r for r in (line or {}).get('replies', []) if next_entry in r['next']]
        if next_entry is not None and len(options) == 1 and options[0]['track']:
            reply = options[0]
            return dict(result, match='inferred_reply', reply=reply['index'],
                        export=reply['export'], cues=reply['track']['cues'])
        return dict(result, match='reply_unidentified')
    if not line:
        return result
    if line['speaker'] == -2 or (line['listener'] == -2 and beat['peer'] > 0):
        return dict(result, match='role_conflict')
    if line['listener'] is not None and line['listener'] >= 0 and beat['peer'] == 0:
        return dict(result, match='role_conflict')
    return dict(result, match='entry', cues=line['cues'], export=line['export'])


def category(intent):
    cues = intent['cues']
    if intent['match'] not in ('entry', 'inferred_reply'):
        return 'unresolved'
    if 'paired_animation' in cues:
        return 'paired_action'
    if 'travel_with_placement' in cues:
        return 'staged_motion'
    if 'authored_facing' in cues or 'placement_key' in cues:
        return 'staged_exchange'
    if 'shot_change' in cues:
        return 'multi_shot_exchange'
    return intent['interaction']


def route(beat, label, intent):
    """Ambiguous target switches can be sampled for calibration only."""
    if intent['match'] == 'role_conflict':
        return 'check_join'
    if label['label'] == 'diverted':
        return 'local_finding'
    if label['reason'] in ('ambiguous_role', 'missing_face', 'self_target', 'missing_target',
                           'remote', 'discontinuous', 'empty'):
        return 'collect'
    rows = beat['samples']
    if intent['interaction'] == 'third_party':
        return 'preserve'
    if len(rows) < 2 or rows[-1][0] <= rows[0][0]:
        return 'collect'
    if label['reason'] == 'target_change':
        if any(r[4] is None or not 0 <= r[4] <= 180 or r[5] is None or r[5] < 0
               or math.hypot(r[1], r[2]) > 30 for r in rows):
            return 'collect'
        if intent['match'] != 'entry':
            return 'collect'
        return 'calibration_only' if intent['cues'] else 'local_review'
    if label['label'] == 'unknown':
        return 'collect'
    return 'preserve' if label['label'] == 'protect' else 'local_pass'
